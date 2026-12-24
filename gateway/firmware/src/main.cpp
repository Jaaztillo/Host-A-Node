#include <Arduino.h>
#include <SPI.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <RadioLib.h>
#include <ArduinoJson.h>
#include "secrets.h"

// ============================================================================
// ValleyFlow Home Gateway - Firmware v2.1
// Hardware: Seeed XIAO ESP32-C3 + Stacked Wio-SX1262 (SKU 113010003)
// Role:     Listens on 915 MHz LoRa for drain nodes, attaches RSSI/SNR +
//           gatewayId, and forwards JSON via HTTPS POST to /api/telemetry.
// ============================================================================

namespace Pins {
    // Stacked Wio-SX1262 for XIAO (SKU 113010003)
    constexpr uint8_t LORA_DIO1  = D1;
    constexpr uint8_t LORA_RST   = D2;
    constexpr uint8_t LORA_BUSY  = D3;
    constexpr uint8_t LORA_NSS   = D4;
    constexpr uint8_t LORA_RF_SW = D5;
}

namespace Config {
    constexpr const char* GATEWAY_ID = "GATE-01";
    constexpr uint32_t SERIAL_BAUD   = 115200;

    // MUST match node/firmware/src/main.cpp exactly
    constexpr float    LORA_FREQ_MHZ   = 915.0f;
    constexpr float    LORA_BW_KHZ     = 125.0f;
    constexpr uint8_t  LORA_SF         = 9;
    constexpr uint8_t  LORA_CR         = 7;
    constexpr uint8_t  LORA_SYNC_WORD  = 0x12;
    constexpr int8_t   LORA_TX_POWER   = 22;
    constexpr uint16_t LORA_PREAMBLE   = 8;
    constexpr float    LORA_TCXO_VOLTS = 1.8f;

    constexpr uint32_t WIFI_RETRY_MS   = 10000;
    constexpr uint32_t HTTP_TIMEOUT_MS = 10000;
}

SX1262 radio = new Module(
    Pins::LORA_NSS,
    Pins::LORA_DIO1,
    Pins::LORA_RST,
    Pins::LORA_BUSY
);

volatile bool packetReceived = false;
uint32_t lastWifiAttemptMs = 0;

void IRAM_ATTR onLoRaPacketReceived() {
    packetReceived = true;
}

void connectWiFi() {
    if (WiFi.status() == WL_CONNECTED) {
        return;
    }

    Serial.printf("[WiFi] Connecting to %s", Secrets::WIFI_SSID);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(Secrets::WIFI_SSID, Secrets::WIFI_PASSWORD);

    const uint32_t startMs = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - startMs < 15000) {
        delay(250);
        Serial.print(".");
    }
    Serial.println();

    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("[WiFi] Connected! IP: %s\n", WiFi.localIP().toString().c_str());
    } else {
        Serial.println("[WiFi] Connection timed out — will retry automatically");
    }
}

bool initLoRa() {
    SPI.begin();

    int16_t state = radio.begin(
        Config::LORA_FREQ_MHZ,
        Config::LORA_BW_KHZ,
        Config::LORA_SF,
        Config::LORA_CR,
        Config::LORA_SYNC_WORD,
        Config::LORA_TX_POWER,
        Config::LORA_PREAMBLE,
        Config::LORA_TCXO_VOLTS
    );

    if (state != RADIOLIB_ERR_NONE) {
        Serial.printf("[LoRa] Init failed, code: %d\n", state);
        return false;
    }

    radio.setDio2AsRfSwitch(true);
    radio.setRfSwitchPins(Pins::LORA_RF_SW, RADIOLIB_NC);
    radio.setCRC(true);
    radio.setPacketReceivedAction(onLoRaPacketReceived);

    state = radio.startReceive();
    if (state != RADIOLIB_ERR_NONE) {
        Serial.printf("[LoRa] startReceive failed, code: %d\n", state);
        return false;
    }

    Serial.println("[LoRa] Listening on 915.0 MHz...");
    return true;
}

bool forwardTelemetry(const String& jsonPayload) {
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("[HTTP] Skipped POST — Wi-Fi disconnected");
        return false;
    }

    WiFiClientSecure client;
    // Prototype mode: skips root CA pinning so Vercel cert rotations don't break uploads
    client.setInsecure();

    HTTPClient http;
    http.setTimeout(Config::HTTP_TIMEOUT_MS);

    if (!http.begin(client, Secrets::TELEMETRY_URL)) {
        Serial.println("[HTTP] Failed to initialize HTTPS connection");
        return false;
    }

    http.addHeader("Content-Type", "application/json");
    if (strlen(Secrets::TELEMETRY_API_KEY) > 0) {
        http.addHeader("x-api-key", Secrets::TELEMETRY_API_KEY);
    }

    const int statusCode = http.POST(jsonPayload);
    const String responseBody = http.getString();
    http.end();

    if (statusCode >= 200 && statusCode < 300) {
        Serial.printf("[HTTP] %d OK -> %s\n", statusCode, responseBody.c_str());
        return true;
    }

    Serial.printf("[HTTP] Failed (%d) -> %s\n", statusCode, responseBody.c_str());
    return false;
}

void handleIncomingPacket() {
    String rawPayload;
    const int16_t state = radio.readData(rawPayload);
    const float rssi = roundf(radio.getRSSI() * 10.0f) / 10.0f;
    const float snr  = roundf(radio.getSNR() * 10.0f) / 10.0f;

    // Immediately return radio to receive mode so we don't miss another node during HTTPS POST
    radio.startReceive();

    if (state == RADIOLIB_ERR_CRC_MISMATCH) {
        Serial.println("[LoRa] Dropped corrupted packet (CRC mismatch)");
        return;
    }
    if (state != RADIOLIB_ERR_NONE) {
        Serial.printf("[LoRa] Read error, code: %d\n", state);
        return;
    }

    Serial.printf(
        "[LoRa] RX (RSSI: %.1f dBm, SNR: %.1f dB): %s\n",
        rssi,
        snr,
        rawPayload.c_str()
    );

    JsonDocument doc;
    const DeserializationError err = deserializeJson(doc, rawPayload);
    if (err) {
        Serial.printf("[JSON] Ignoring non-JSON packet: %s\n", err.c_str());
        return;
    }

    if (!doc["nodeId"].is<const char*>()) {
        Serial.println("[JSON] Ignoring packet missing nodeId");
        return;
    }

    // Append gateway metadata expected by app/api/telemetry/route.ts
    doc["gatewayId"] = Config::GATEWAY_ID;
    doc["rssi"] = rssi;
    doc["snr"] = snr;

    String enrichedPayload;
    serializeJson(doc, enrichedPayload);

    // Try once, with one quick retry on transient network error
    if (!forwardTelemetry(enrichedPayload)) {
        delay(500);
        forwardTelemetry(enrichedPayload);
    }
}

void setup() {
    Serial.begin(Config::SERIAL_BAUD);
    delay(1000);

    Serial.println();
    Serial.printf("VALLEYFLOW V2.1 // HOME GATEWAY (%s)\n", Config::GATEWAY_ID);

    connectWiFi();

    if (!initLoRa()) {
        Serial.println("[LoRa] Halted — check Wio-SX1262 pin connections");
        while (true) {
            delay(1000);
        }
    }
}

void loop() {
    if (packetReceived) {
        packetReceived = false;
        handleIncomingPacket();
    }

    // Auto-reconnect Wi-Fi if the home router drops
    if (WiFi.status() != WL_CONNECTED && millis() - lastWifiAttemptMs >= Config::WIFI_RETRY_MS) {
        lastWifiAttemptMs = millis();
        connectWiFi();
    }
}