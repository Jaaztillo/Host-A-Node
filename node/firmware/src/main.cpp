#include <Arduino.h>
#include <SPI.h>
#include <RadioLib.h>
#include <algorithm>

// ============================================================================
// ValleyFlow SensorNode - Firmware v2.1
// Hardware: Seeed XIAO ESP32-C3 + Stacked Wio-SX1262 (SKU 113010003)
//           + DFRobot A02YYUW (3.3V UART) + AO3401A P-MOSFET on D6
// ============================================================================

namespace Pins {
    // Stacked Wio-SX1262 for XIAO (SKU 113010003) control pins
    constexpr uint8_t LORA_DIO1  = D1;
    constexpr uint8_t LORA_RST   = D2;
    constexpr uint8_t LORA_BUSY  = D3;
    constexpr uint8_t LORA_NSS   = D4;
    constexpr uint8_t LORA_RF_SW = D5;

    // ValleyFlow V2.1 PCB sensor pins
    constexpr uint8_t SENSOR_PWR_GATE = D6; // AO3401A Gate (LOW = ON, float = OFF)
    constexpr uint8_t SENSOR_UART_RX  = D7; // Connects to A02YYUW TX wire
}

namespace Config {
    // Change to "NODE-02", "NODE-03", etc. when flashing additional drains
    constexpr const char* NODE_ID = "NODE-01";

    // Set true for 10-second cycles while testing on your desk; false for field use
    constexpr bool BENCH_TEST_MODE = false;

    constexpr uint32_t SERIAL_BAUD      = 115200;
    constexpr uint32_t SENSOR_UART_BAUD = 9600;

    // A02YYUW valid range (matches app/api/telemetry/route.ts: 3 cm to 450 cm)
    constexpr float MIN_DISTANCE_CM = 3.0f;
    constexpr float MAX_DISTANCE_CM = 450.0f;

    // Match website thresholds (<= 80 cm = WARNING, <= 40 cm = FLOODED)
    constexpr float WARNING_THRESHOLD_CM = 80.0f;

    // Adaptive deep-sleep intervals (seconds)
    constexpr uint64_t SLEEP_DRY_SEC   = 30ULL * 60ULL; // 30 min (website window = 35 min)
    constexpr uint64_t SLEEP_STORM_SEC = 2ULL * 60ULL;  // 2 min during rising water
    constexpr uint64_t SLEEP_BENCH_SEC = 10ULL;         // 10 sec in bench test mode

    // Median filter settings for A02YYUW
    constexpr size_t   SAMPLE_COUNT        = 5;
    constexpr uint32_t SENSOR_WARMUP_MS    = 350;
    constexpr uint32_t SENSOR_READ_TIMEOUT = 2500;

    // 915 MHz LoRa radio parameters (home gateway MUST use these exact values)
    constexpr float   LORA_FREQ_MHZ   = 915.0f;
    constexpr float   LORA_BW_KHZ     = 125.0f;
    constexpr uint8_t LORA_SF         = 9;     // Good manhole penetration + low airtime
    constexpr uint8_t LORA_CR         = 7;     // Coding rate 4/7
    constexpr uint8_t LORA_SYNC_WORD  = 0x12;  // Private ValleyFlow sync word
    constexpr int8_t  LORA_TX_POWER   = 22;    // Max +22 dBm (US 915 MHz)
    constexpr uint16_t LORA_PREAMBLE  = 8;
    constexpr float   LORA_TCXO_VOLTS = 1.8f;  // Wio-SX1262 DIO3 TCXO
}

// Persists across ESP32 deep-sleep cycles (resets only on battery swap)
RTC_DATA_ATTR uint32_t wakeCount = 0;

SX1262 radio = new Module(
    Pins::LORA_NSS,
    Pins::LORA_DIO1,
    Pins::LORA_RST,
    Pins::LORA_BUSY
);

HardwareSerial SensorSerial(1);

struct SensorReading {
    float distanceCm;
    bool valid;
};

void setSensorPower(bool on) {
    if (on) {
        // Pull AO3401A P-MOSFET gate LOW to connect 3.3V to A02YYUW
        pinMode(Pins::SENSOR_PWR_GATE, OUTPUT);
        digitalWrite(Pins::SENSOR_PWR_GATE, LOW);
    } else {
        // Release pin to high-Z so the external 100 kOhm pull-up locks MOSFET OFF (0 uA)
        digitalWrite(Pins::SENSOR_PWR_GATE, HIGH);
        pinMode(Pins::SENSOR_PWR_GATE, INPUT);
    }
}

// Reads one checksum-verified 4-byte UART frame from DFRobot A02YYUW:
// [0xFF] [DATA_H] [DATA_L] [SUM] where SUM = (0xFF + DATA_H + DATA_L) & 0xFF
bool readSingleA02Frame(float& outDistanceCm, uint32_t deadlineMs) {
    uint8_t frame[4] = {0};

    while (millis() < deadlineMs) {
        if (SensorSerial.available() < 4) {
            delay(5);
            continue;
        }

        if (SensorSerial.read() != 0xFF) {
            continue; // Re-sync to frame header
        }

        frame[0] = 0xFF;
        frame[1] = static_cast<uint8_t>(SensorSerial.read());
        frame[2] = static_cast<uint8_t>(SensorSerial.read());
        frame[3] = static_cast<uint8_t>(SensorSerial.read());

        const uint8_t checksum = static_cast<uint8_t>(
            (frame[0] + frame[1] + frame[2]) & 0xFF
        );
        if (checksum != frame[3]) {
            continue;
        }

        const uint16_t distanceMm =
            (static_cast<uint16_t>(frame[1]) << 8) | frame[2];
        const float distanceCm = distanceMm / 10.0f;

        if (distanceCm >= Config::MIN_DISTANCE_CM &&
            distanceCm <= Config::MAX_DISTANCE_CM) {
            outDistanceCm = distanceCm;
            return true;
        }
    }

    return false;
}

SensorReading measureWaterDistance() {
    setSensorPower(true);
    SensorSerial.begin(
        Config::SENSOR_UART_BAUD,
        SERIAL_8N1,
        Pins::SENSOR_UART_RX,
        -1 // TX unused (RX left open for processed auto-output)
    );

    delay(Config::SENSOR_WARMUP_MS);

    // Flush any partial startup bytes
    while (SensorSerial.available() > 0) {
        SensorSerial.read();
    }

    float samples[Config::SAMPLE_COUNT] = {0.0f};
    size_t validCount = 0;
    const uint32_t deadlineMs = millis() + Config::SENSOR_READ_TIMEOUT;

    while (validCount < Config::SAMPLE_COUNT && millis() < deadlineMs) {
        float distCm = 0.0f;
        if (readSingleA02Frame(distCm, deadlineMs)) {
            samples[validCount++] = distCm;
        }
    }

    SensorSerial.end();
    pinMode(Pins::SENSOR_UART_RX, INPUT);
    setSensorPower(false);

    if (validCount == 0) {
        return {0.0f, false};
    }

    // Median rejects random water-drop or echo spikes
    std::sort(samples, samples + validCount);
    const float medianCm = samples[validCount / 2];

    return {medianCm, true};
}

String buildTelemetryJson(const SensorReading& reading, uint32_t currentWake) {
    char payload[128];

    if (reading.valid) {
        snprintf(
            payload,
            sizeof(payload),
            "{\"nodeId\":\"%s\",\"distanceCm\":%.1f,\"valid\":true,\"wakeCount\":%lu}",
            Config::NODE_ID,
            reading.distanceCm,
            static_cast<unsigned long>(currentWake)
        );
    } else {
        snprintf(
            payload,
            sizeof(payload),
            "{\"nodeId\":\"%s\",\"distanceCm\":null,\"valid\":false,\"wakeCount\":%lu}",
            Config::NODE_ID,
            static_cast<unsigned long>(currentWake)
        );
    }

    return String(payload);
}

bool transmitLoRaPacket(String payload) {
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

    // Configure Wio-SX1262 RF switch
    radio.setDio2AsRfSwitch(true);
    radio.setRfSwitchPins(Pins::LORA_RF_SW, RADIOLIB_NC);
    radio.setCRC(true);

    state = radio.transmit(payload);

    // Put SX1262 into deep sleep (~1.6 uA) before ESP32 sleeps
    radio.sleep(false);
    pinMode(Pins::LORA_RF_SW, INPUT);

    if (state != RADIOLIB_ERR_NONE) {
        Serial.printf("[LoRa] TX failed, code: %d\n", state);
        return false;
    }

    Serial.println("[LoRa] Packet transmitted OK");
    return true;
}

uint64_t chooseSleepSeconds(const SensorReading& reading) {
    if (Config::BENCH_TEST_MODE) {
        return Config::SLEEP_BENCH_SEC;
    }

    if (reading.valid && reading.distanceCm <= Config::WARNING_THRESHOLD_CM) {
        return Config::SLEEP_STORM_SEC; // Rising water: poll every 2 min
    }

    return Config::SLEEP_DRY_SEC; // Dry/nominal: poll every 30 min
}

void setup() {
    // Ensures sensor MOSFET starts OFF immediately on boot
    setSensorPower(false);

    Serial.begin(Config::SERIAL_BAUD);
    if (Config::BENCH_TEST_MODE) {
        delay(1200); // Extra time to catch USB serial output
    } else {
        delay(100);
    }

    wakeCount++;

    Serial.printf(
        "\nVALLEYFLOW V2.1 // %s (Wake #%lu)\n",
        Config::NODE_ID,
        static_cast<unsigned long>(wakeCount)
    );

    // Power on A02YYUW, take distance reading, power back off
    const SensorReading reading = measureWaterDistance();

    // Build JSON matching /api/telemetry fields
    const String payload = buildTelemetryJson(reading, wakeCount);
    Serial.print("[Telemetry] ");
    Serial.println(payload);

    // Transmit over 915 MHz LoRa
    transmitLoRaPacket(payload);

    // Enter deep sleep
    const uint64_t sleepSec = chooseSleepSeconds(reading);
    Serial.printf("[Sleep] Entering deep sleep for %llu s...\n", sleepSec);
    Serial.flush();

    esp_sleep_enable_timer_wakeup(sleepSec * 1000000ULL);
    esp_deep_sleep_start();
}

void loop() {
}