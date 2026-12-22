#pragma once

#include <stdint.h>

enum class WeatherStatus : uint8_t {
  Loading,
  Ok,
  Offline,
  RequestFailed,
};

enum class WeatherIconType : uint8_t {
  ClearDay,
  ClearNight,
  PartlyCloudyDay,
  PartlyCloudyNight,
  Cloudy,
  Fog,
  Rain,
  Storm,
  Unknown,
};

const char* weatherStatusToString(WeatherStatus status);
WeatherIconType weatherCodeToIcon(uint8_t weatherCode, bool isDay);
const char* weatherCodeToDescription(uint8_t weatherCode);

struct WeatherData {
  float temperatureC = 0.0f;
  float apparentTempC = 0.0f;
  uint8_t humidityPct = 0;
  float windSpeedKmh = 0.0f;
  uint8_t weatherCode = 0;
  bool isDay = true;
};

struct WeatherSnapshot {
  WeatherStatus status = WeatherStatus::Loading;
  bool hasData = false;
  WeatherData data;
};

class WeatherService {
 public:
  WeatherService(double latitude, double longitude);
  WeatherStatus fetchCurrent(WeatherData& data);

 private:
  double _latitude;
  double _longitude;
};
