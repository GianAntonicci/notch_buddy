#pragma once

#include <stdint.h>

#if defined(__has_include)
#if __has_include("config.h")
#include "config.h"
#else
#include "config.example.h"
#endif
#else
#include "config.example.h"
#endif

#ifndef SHOW_FACE
#define SHOW_FACE true
#endif
#ifndef SHOW_SPOTIFY
#define SHOW_SPOTIFY true
#endif
#ifndef SHOW_GITHUB
#define SHOW_GITHUB true
#endif
#ifndef SHOW_CLOCK
#define SHOW_CLOCK true
#endif
#ifndef SHOW_WEATHER
#define SHOW_WEATHER true
#endif
#ifndef SHOW_CHATGPT
#define SHOW_CHATGPT false
#endif
#ifndef SHOW_ANTIGRAVITY
#define SHOW_ANTIGRAVITY false
#endif

#ifndef AUTO_ROTATE_INTERVAL_MS
#define AUTO_ROTATE_INTERVAL_MS 30000UL
#endif
#ifndef TZ_OFFSET_HOURS
#define TZ_OFFSET_HOURS -3L
#endif
#ifndef WEATHER_LAT
#define WEATHER_LAT -23.5505
#endif
#ifndef WEATHER_LON
#define WEATHER_LON -46.6333
#endif
#ifndef DISPLAY_BRIGHTNESS
#define DISPLAY_BRIGHTNESS 170
#endif
#ifndef DISPLAY_USB_BRIGHTNESS
#define DISPLAY_USB_BRIGHTNESS 220
#endif
#ifndef DISPLAY_DIM_BRIGHTNESS
#define DISPLAY_DIM_BRIGHTNESS 60
#endif
#ifndef DISPLAY_DIM_TIMEOUT_MS
#define DISPLAY_DIM_TIMEOUT_MS 60000UL
#endif
#ifndef DISPLAY_SLEEP_TIMEOUT_MS
#define DISPLAY_SLEEP_TIMEOUT_MS 300000UL
#endif
#ifndef SHOW_BATTERY_HUD
#define SHOW_BATTERY_HUD true
#endif
#ifndef BATTERY_ADC_PIN
#define BATTERY_ADC_PIN 4
#endif
#ifndef BATTERY_DIVIDER_RATIO
#define BATTERY_DIVIDER_RATIO 3.0f
#endif
#ifndef BATTERY_LOW_SLEEP_MV
#define BATTERY_LOW_SLEEP_MV 3300
#endif

namespace user_config {

constexpr bool kShowSpotify = (SHOW_SPOTIFY);
constexpr bool kShowGitHub = (SHOW_GITHUB);
constexpr bool kShowClock = (SHOW_CLOCK);
constexpr bool kShowWeather = (SHOW_WEATHER);
constexpr bool kShowChatGPT = (SHOW_CHATGPT);
constexpr bool kShowAntigravity = (SHOW_ANTIGRAVITY);

constexpr bool kAnyAppEnabled = kShowSpotify || kShowGitHub || kShowClock ||
                                kShowWeather || kShowChatGPT ||
                                kShowAntigravity;

// Garante que pelo menos uma tela esteja ativa para a tela nunca ficar preta.
constexpr bool kShowFace = (SHOW_FACE) || !kAnyAppEnabled;

constexpr uint32_t kAutoRotateIntervalMs =
    static_cast<uint32_t>(AUTO_ROTATE_INTERVAL_MS);
constexpr long kGmtOffsetSec = static_cast<long>(TZ_OFFSET_HOURS) * 3600L;
constexpr double kWeatherLat = WEATHER_LAT;
constexpr double kWeatherLon = WEATHER_LON;
constexpr uint8_t kDisplayBrightness =
    static_cast<uint8_t>(DISPLAY_BRIGHTNESS);
constexpr uint8_t kDisplayUsbBrightness =
    static_cast<uint8_t>(DISPLAY_USB_BRIGHTNESS);
constexpr uint8_t kDisplayDimBrightness =
    static_cast<uint8_t>(DISPLAY_DIM_BRIGHTNESS);
constexpr uint32_t kDisplayDimTimeoutMs =
    static_cast<uint32_t>(DISPLAY_DIM_TIMEOUT_MS);
constexpr uint32_t kDisplaySleepTimeoutMs =
    static_cast<uint32_t>(DISPLAY_SLEEP_TIMEOUT_MS);
constexpr bool kShowBatteryHud = (SHOW_BATTERY_HUD);
constexpr int8_t kBatteryAdcPin = static_cast<int8_t>(BATTERY_ADC_PIN);
constexpr float kBatteryDividerRatio = static_cast<float>(BATTERY_DIVIDER_RATIO);
constexpr uint16_t kBatteryLowSleepMv =
    static_cast<uint16_t>(BATTERY_LOW_SLEEP_MV);

}  // namespace user_config
