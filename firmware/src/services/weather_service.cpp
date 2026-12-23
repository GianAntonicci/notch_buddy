#include "services/weather_service.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <stdio.h>

namespace {

constexpr char kOpenMeteoBaseUrl[] = "https://api.open-meteo.com/v1/forecast";

}  // namespace

const char* weatherStatusToString(WeatherStatus status) {
  switch (status) {
    case WeatherStatus::Loading:
      return "LOADING";
    case WeatherStatus::Ok:
      return "OK";
    case WeatherStatus::Offline:
      return "OFFLINE";
    case WeatherStatus::RequestFailed:
      return "REQUEST_FAILED";
  }
  return "UNKNOWN";
}

WeatherIconType weatherCodeToIcon(uint8_t weatherCode, bool isDay) {
  switch (weatherCode) {
    case 0:
      return isDay ? WeatherIconType::ClearDay : WeatherIconType::ClearNight;
    case 1:
    case 2:
      return isDay ? WeatherIconType::PartlyCloudyDay
                   : WeatherIconType::PartlyCloudyNight;
    case 3:
      return WeatherIconType::Cloudy;
    case 45:
    case 48:
      return WeatherIconType::Fog;
    case 51:
    case 53:
    case 55:
    case 56:
    case 57:
    case 61:
    case 63:
    case 66:
    case 80:
    case 81:
      return WeatherIconType::Rain;
    case 65:
    case 67:
    case 82:
    case 95:
    case 96:
    case 99:
      return WeatherIconType::Storm;
    case 71:
    case 73:
    case 75:
    case 77:
    case 85:
    case 86:
      return WeatherIconType::Cloudy;
    default:
      return WeatherIconType::Unknown;
  }
}

const char* weatherCodeToDescription(uint8_t weatherCode) {
  switch (weatherCode) {
    case 0:
      return "Ceu limpo";
    case 1:
      return "Predom. limpo";
    case 2:
      return "Parcial. nublado";
    case 3:
      return "Nublado";
    case 45:
    case 48:
      return "Neblina";
    case 51:
    case 53:
    case 55:
    case 56:
    case 57:
      return "Garoa";
    case 61:
    case 63:
    case 66:
    case 80:
    case 81:
      return "Chuva";
    case 65:
    case 67:
    case 82:
      return "Chuva forte";
    case 71:
    case 73:
    case 75:
    case 77:
    case 85:
    case 86:
      return "Neve";
    case 95:
      return "Tempestade";
    case 96:
    case 99:
      return "Tempestade forte";
    default:
      return "Indisponivel";
  }
}

WeatherService::WeatherService(double latitude, double longitude)
    : _latitude(latitude), _longitude(longitude) {}

WeatherStatus WeatherService::fetchCurrent(WeatherData& data) {
  const uint32_t startMs = millis();

  char url[256];
  snprintf(
      url, sizeof(url),
      "%s?latitude=%.4f&longitude=%.4f"
      "&current=temperature_2m,relative_humidity_2m,apparent_temperature,"
      "is_day,weather_code,wind_speed_10m"
      "&timezone=America%%2FSao_Paulo",
      kOpenMeteoBaseUrl, _latitude, _longitude);

  Serial.printf("[Weather] GET Open-Meteo (heap=%lu, internal=%lu)\n",
                static_cast<unsigned long>(ESP.getFreeHeap()),
                static_cast<unsigned long>(
                    heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));

  WiFiClientSecure client;
  client.setInsecure();
  client.setHandshakeTimeout(15);
  client.setTimeout(12);

  HTTPClient http;
  http.useHTTP10(true);
  http.setReuse(false);
  http.setConnectTimeout(10000);
  http.setTimeout(12000);
  if (!http.begin(client, url)) {
    Serial.printf("[Weather] http.begin() falhou (%lu ms)\n",
                  static_cast<unsigned long>(millis() - startMs));
    client.stop();
    return WeatherStatus::RequestFailed;
  }

  http.setUserAgent("ESP32-Buddy");
  http.addHeader("Accept", "application/json");
  http.addHeader("Accept-Encoding", "identity");

  const int code = http.GET();
  const uint32_t elapsedMs = millis() - startMs;

  if (code != HTTP_CODE_OK) {
    if (code < 0) {
      char tlsErr[128] = {};
      const int tlsCode = client.lastError(tlsErr, sizeof(tlsErr));
      Serial.printf(
          "[Weather] Erro HTTP %d (%s) em %lu ms | TLS err=%d (%s)\n", code,
          HTTPClient::errorToString(code).c_str(),
          static_cast<unsigned long>(elapsedMs), tlsCode,
          tlsErr[0] ? tlsErr : "nenhum");
    } else {
      Serial.printf("[Weather] HTTP %d em %lu ms\n", code,
                    static_cast<unsigned long>(elapsedMs));
    }
    http.end();
    client.stop();
    return WeatherStatus::RequestFailed;
  }

  const String payload = http.getString();
  http.end();
  client.stop();

  JsonDocument filter;
  filter["current"]["temperature_2m"] = true;
  filter["current"]["relative_humidity_2m"] = true;
  filter["current"]["apparent_temperature"] = true;
  filter["current"]["is_day"] = true;
  filter["current"]["weather_code"] = true;
  filter["current"]["wind_speed_10m"] = true;

  JsonDocument json;
  const DeserializationError err =
      deserializeJson(json, payload, DeserializationOption::Filter(filter));
  if (err) {
    Serial.printf("[Weather] Erro no parse JSON (%s) em %lu ms\n", err.c_str(),
                  static_cast<unsigned long>(millis() - startMs));
    return WeatherStatus::RequestFailed;
  }

  const JsonVariantConst current = json["current"];
  if (!current["temperature_2m"].is<float>() ||
      !current["weather_code"].is<int>()) {
    Serial.println("[Weather] Resposta sem campos obrigatorios em 'current'.");
    return WeatherStatus::RequestFailed;
  }

  WeatherData updated;
  updated.temperatureC = current["temperature_2m"].as<float>();
  updated.apparentTempC =
      current["apparent_temperature"] | updated.temperatureC;
  const int humidity = current["relative_humidity_2m"] | 0;
  updated.humidityPct =
      static_cast<uint8_t>(constrain(humidity, 0, 100));
  updated.windSpeedKmh = current["wind_speed_10m"] | 0.0f;
  const int wmoCode = current["weather_code"].as<int>();
  updated.weatherCode =
      static_cast<uint8_t>(constrain(wmoCode, 0, 255));
  updated.isDay = (current["is_day"] | 1) != 0;

  data = updated;
  Serial.printf(
      "[Weather] OK em %lu ms | %.1f C (sens %.1f C) | %u%% | %.1f km/h | WMO %u (%s) | %s\n",
      static_cast<unsigned long>(millis() - startMs), data.temperatureC,
      data.apparentTempC, static_cast<unsigned>(data.humidityPct),
      data.windSpeedKmh, static_cast<unsigned>(data.weatherCode),
      weatherCodeToDescription(data.weatherCode),
      data.isDay ? "dia" : "noite");

  return WeatherStatus::Ok;
}
