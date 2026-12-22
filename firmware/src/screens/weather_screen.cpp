#include "screens/weather_screen.h"

#include <math.h>

#include "assets/weather_icons.h"
#include "config/display_config.h"

namespace {

constexpr uint32_t kForeground = 0xF0F6FC;
constexpr uint32_t kMuted = 0x9AA8B6;
constexpr uint32_t kAccent = 0x7EC4FF;
constexpr uint32_t kWarmAccent = 0xFFD54F;
constexpr uint32_t kRainAccent = 0x4FC3F7;
constexpr uint32_t kCardBg = 0x111A24;

constexpr int32_t kMargin = 24;
constexpr int32_t kContentWidth = display_config::kWidth - 2 * kMargin;
constexpr int32_t kIconGap = 16;
constexpr int32_t kHeroTextWidth =
    kContentWidth - assets::kWeatherIconWidth - kIconGap;
constexpr int32_t kGap = 9;
constexpr int32_t kCardWidth = (kContentWidth - 2 * kGap) / 3;

lv_obj_t* addLabel(lv_obj_t* parent, const char* text, const lv_font_t* font,
                   uint32_t color, int32_t x, int32_t y) {
  lv_obj_t* label = lv_label_create(parent);
  lv_label_set_text(label, text);
  lv_obj_set_style_text_font(label, font, LV_PART_MAIN);
  lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN);
  lv_obj_set_pos(label, x, y);
  return label;
}

lv_obj_t* addInfoCard(lv_obj_t* parent, int32_t column, const char* title,
                      const lv_font_t* valueFont, int32_t valueY) {
  lv_obj_t* card = lv_obj_create(parent);
  lv_obj_remove_style_all(card);
  lv_obj_set_size(card, kCardWidth, 84);
  lv_obj_set_pos(card, kMargin + column * (kCardWidth + kGap), 150);
  lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(card, lv_color_hex(kCardBg), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(card, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_radius(card, 12, LV_PART_MAIN);

  addLabel(card, title, &lv_font_montserrat_12, kMuted, 12, 12);
  lv_obj_t* value = addLabel(card, "--", valueFont, kForeground, 12, valueY);
  lv_obj_set_width(value, kCardWidth - 24);
  lv_label_set_long_mode(value, LV_LABEL_LONG_DOT);
  return value;
}

const char* statusText(WeatherStatus status) {
  switch (status) {
    case WeatherStatus::Loading:
      return "Atualizando";
    case WeatherStatus::Ok:
      return "Atualizado";
    case WeatherStatus::Offline:
      return "Sem Wi-Fi";
    case WeatherStatus::RequestFailed:
      return "Erro na consulta";
  }
  return "";
}

const lv_image_dsc_t* iconForType(WeatherIconType icon) {
  switch (icon) {
    case WeatherIconType::ClearDay:
      return &assets::kWeatherIconClearDay;
    case WeatherIconType::ClearNight:
      return &assets::kWeatherIconClearNight;
    case WeatherIconType::PartlyCloudyDay:
      return &assets::kWeatherIconPartlyCloudyDay;
    case WeatherIconType::PartlyCloudyNight:
      return &assets::kWeatherIconPartlyCloudyNight;
    case WeatherIconType::Cloudy:
      return &assets::kWeatherIconCloudy;
    case WeatherIconType::Fog:
      return &assets::kWeatherIconFog;
    case WeatherIconType::Rain:
      return &assets::kWeatherIconRain;
    case WeatherIconType::Storm:
      return &assets::kWeatherIconStorm;
    case WeatherIconType::Unknown:
      return &assets::kWeatherIconUnknown;
  }
  return &assets::kWeatherIconUnknown;
}

uint32_t conditionColor(WeatherIconType icon) {
  switch (icon) {
    case WeatherIconType::ClearDay:
    case WeatherIconType::Storm:
      return kWarmAccent;
    case WeatherIconType::Rain:
      return kRainAccent;
    default:
      return kAccent;
  }
}

}  // namespace

void WeatherScreen::create(lv_obj_t* parent) {
  if (parent == nullptr) {
    return;
  }

  addLabel(parent, "Clima - Sao Paulo", &lv_font_montserrat_14, kAccent,
           kMargin, 22);
  _status = addLabel(parent, statusText(WeatherStatus::Loading),
                     &lv_font_montserrat_12, kMuted, 0, 0);
  lv_obj_align(_status, LV_ALIGN_TOP_RIGHT, -kMargin, 24);

  _tempLabel = addLabel(parent, "--\xC2\xB0" "C", &lv_font_montserrat_48,
                        kForeground, kMargin, 50);
  _conditionLabel = addLabel(parent, "Carregando...", &lv_font_montserrat_20,
                             kAccent, kMargin, 108);
  lv_obj_set_width(_conditionLabel, kHeroTextWidth);
  lv_label_set_long_mode(_conditionLabel, LV_LABEL_LONG_DOT);

  _iconImage = lv_image_create(parent);
  lv_image_set_src(_iconImage, &assets::kWeatherIconUnknown);
  lv_obj_align(_iconImage, LV_ALIGN_TOP_RIGHT, -kMargin, 48);

  _feelsLikeLabel =
      addInfoCard(parent, 0, "Sensacao", &lv_font_montserrat_22, 36);
  _humidityLabel =
      addInfoCard(parent, 1, "Umidade", &lv_font_montserrat_22, 36);
  _windLabel = addInfoCard(parent, 2, "Vento", &lv_font_montserrat_16, 40);

  lv_obj_t* back = addLabel(parent, LV_SYMBOL_LEFT " Relogio",
                            &lv_font_montserrat_12, kMuted, 0, 0);
  lv_obj_align(back, LV_ALIGN_TOP_RIGHT, -kMargin, 248);
}

void WeatherScreen::update(const WeatherSnapshot& snapshot) {
  if (_status == nullptr) {
    return;
  }

  lv_label_set_text_fmt(
      _status, "%s%s", statusText(snapshot.status),
      snapshot.hasData && snapshot.status != WeatherStatus::Ok ? " (em cache)"
                                                               : "");

  if (!snapshot.hasData) {
    return;
  }

  const WeatherData& data = snapshot.data;
  const WeatherIconType iconType =
      weatherCodeToIcon(data.weatherCode, data.isDay);

  const int tempRounded = static_cast<int>(lroundf(data.temperatureC));
  const int feelsRounded = static_cast<int>(lroundf(data.apparentTempC));
  const int windRounded = static_cast<int>(lroundf(data.windSpeedKmh));

  lv_label_set_text_fmt(_tempLabel, "%d\xC2\xB0" "C", tempRounded);
  lv_label_set_text(_conditionLabel,
                    weatherCodeToDescription(data.weatherCode));
  lv_obj_set_style_text_color(_conditionLabel,
                              lv_color_hex(conditionColor(iconType)),
                              LV_PART_MAIN);
  lv_image_set_src(_iconImage, iconForType(iconType));

  lv_label_set_text_fmt(_feelsLikeLabel, "%d\xC2\xB0" "C", feelsRounded);
  lv_label_set_text_fmt(_humidityLabel, "%u%%",
                        static_cast<unsigned>(data.humidityPct));
  lv_label_set_text_fmt(_windLabel, "%d km/h", windRounded);
}
