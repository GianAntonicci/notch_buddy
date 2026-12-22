#pragma once

#include <lvgl.h>

#include "services/weather_service.h"

class WeatherScreen {
 public:
  void create(lv_obj_t* parent);
  void update(const WeatherSnapshot& snapshot);

 private:
  lv_obj_t* _status = nullptr;
  lv_obj_t* _tempLabel = nullptr;
  lv_obj_t* _conditionLabel = nullptr;
  lv_obj_t* _iconImage = nullptr;
  lv_obj_t* _feelsLikeLabel = nullptr;
  lv_obj_t* _humidityLabel = nullptr;
  lv_obj_t* _windLabel = nullptr;
};
