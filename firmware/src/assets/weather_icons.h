#pragma once

#include <lvgl.h>
#include <stdint.h>

namespace assets {

constexpr uint16_t kWeatherIconWidth = 88;
constexpr uint16_t kWeatherIconHeight = 88;

extern const lv_image_dsc_t kWeatherIconClearDay;
extern const lv_image_dsc_t kWeatherIconClearNight;
extern const lv_image_dsc_t kWeatherIconPartlyCloudyDay;
extern const lv_image_dsc_t kWeatherIconPartlyCloudyNight;
extern const lv_image_dsc_t kWeatherIconCloudy;
extern const lv_image_dsc_t kWeatherIconFog;
extern const lv_image_dsc_t kWeatherIconRain;
extern const lv_image_dsc_t kWeatherIconStorm;
extern const lv_image_dsc_t kWeatherIconUnknown;

}  // namespace assets
