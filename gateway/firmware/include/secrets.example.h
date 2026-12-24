// Copy this file to include/secrets.h and fill in your real credentials.

#pragma once

namespace Secrets {
    // Home 2.4 GHz Wi-Fi (ESP32-C3 does not support 5 GHz Wi-Fi)
    constexpr const char* WIFI_SSID     = "YOUR_WIFI_NAME";
    constexpr const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";

    // Must match TELEMETRY_API_KEY in your Vercel environment variables
    constexpr const char* TELEMETRY_URL     = "https://valleyflow-rgv.vercel.app/api/telemetry";
    constexpr const char* TELEMETRY_API_KEY = "YOUR_TELEMETRY_API_KEY";
}