#include "screens/clock_screen.h"

#include <stdio.h>

#include "config/display_config.h"

namespace {

constexpr uint32_t kForeground = 0xF0F6FC;
constexpr uint32_t kMuted = 0x9AA8B6;
constexpr uint32_t kAccent = 0x7EC4FF;
constexpr uint32_t kCardBg = 0x111A24;
constexpr int32_t kMargin = 24;
constexpr int32_t kContentWidth = display_config::kWidth - 2 * kMargin;
constexpr int32_t kGap = 9;
constexpr int32_t kCardWidth = (kContentWidth - 2 * kGap) / 3;
constexpr uint32_t kRefreshIntervalMs = 250;
constexpr time_t kFirstValidTime = 1704067200;  // 2024-01-01 UTC

constexpr const char* kWeekdays[7] = {
    "Domingo",       "Segunda-feira", "Terca-feira", "Quarta-feira",
    "Quinta-feira",  "Sexta-feira",   "Sabado",
};

constexpr const char* kMonths[12] = {
    "Janeiro",  "Fevereiro", "Marco",    "Abril",
    "Maio",     "Junho",     "Julho",    "Agosto",
    "Setembro", "Outubro",   "Novembro", "Dezembro",
};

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
                      const lv_font_t* valueFont) {
  lv_obj_t* card = lv_obj_create(parent);
  lv_obj_remove_style_all(card);
  lv_obj_set_size(card, kCardWidth, 84);
  lv_obj_set_pos(card, kMargin + column * (kCardWidth + kGap), 150);
  lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(card, lv_color_hex(kCardBg), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(card, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_radius(card, 12, LV_PART_MAIN);

  addLabel(card, title, &lv_font_montserrat_12, kMuted, 12, 12);
  lv_obj_t* value = addLabel(card, "--", valueFont, kForeground, 12, 36);
  lv_obj_set_width(value, kCardWidth - 24);
  lv_label_set_long_mode(value, LV_LABEL_LONG_DOT);
  return value;
}

}  // namespace

void ClockScreen::create(lv_obj_t* parent) {
  if (parent == nullptr) {
    return;
  }

  addLabel(parent, "Relogio", &lv_font_montserrat_14, kAccent, kMargin, 22);
  _status = addLabel(parent, "Aguardando NTP", &lv_font_montserrat_12, kMuted,
                     0, 0);
  lv_obj_align(_status, LV_ALIGN_TOP_RIGHT, -kMargin, 24);

  _timeLabel = addLabel(parent, "--:--:--", &lv_font_montserrat_48, kForeground,
                        kMargin, 48);
  _weekdayLabel = addLabel(parent, "--", &lv_font_montserrat_20, kAccent,
                           kMargin, 110);

  _batteryBadge = lv_obj_create(parent);
  lv_obj_set_size(_batteryBadge, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_align(_batteryBadge, LV_ALIGN_TOP_RIGHT, -kMargin, 108);
  lv_obj_set_style_bg_color(_batteryBadge, lv_color_hex(kCardBg), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(_batteryBadge, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_border_width(_batteryBadge, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(_batteryBadge, 8, LV_PART_MAIN);
  lv_obj_set_style_pad_hor(_batteryBadge, 8, LV_PART_MAIN);
  lv_obj_set_style_pad_ver(_batteryBadge, 4, LV_PART_MAIN);
  lv_obj_set_flex_flow(_batteryBadge, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(_batteryBadge, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(_batteryBadge, 6, LV_PART_MAIN);
  lv_obj_remove_flag(_batteryBadge, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(_batteryBadge, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(_batteryBadge, LV_OBJ_FLAG_HIDDEN);

  lv_obj_t* outline = lv_obj_create(_batteryBadge);
  lv_obj_set_size(outline, 20, 10);
  lv_obj_set_style_bg_opa(outline, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_color(outline, lv_color_hex(kMuted), LV_PART_MAIN);
  lv_obj_set_style_border_width(outline, 1, LV_PART_MAIN);
  lv_obj_set_style_radius(outline, 2, LV_PART_MAIN);
  lv_obj_set_style_pad_all(outline, 1, LV_PART_MAIN);
  lv_obj_remove_flag(outline, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(outline, LV_OBJ_FLAG_SCROLLABLE);

  _batteryFill = lv_obj_create(outline);
  lv_obj_set_size(_batteryFill, 16, 6);
  lv_obj_align(_batteryFill, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_set_style_border_width(_batteryFill, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(_batteryFill, 1, LV_PART_MAIN);
  lv_obj_set_style_pad_all(_batteryFill, 0, LV_PART_MAIN);
  lv_obj_remove_flag(_batteryFill, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(_batteryFill, LV_OBJ_FLAG_SCROLLABLE);

  _batteryLabel = lv_label_create(_batteryBadge);
  lv_obj_set_style_text_font(_batteryLabel, &lv_font_montserrat_12,
                             LV_PART_MAIN);
  lv_obj_set_style_text_color(_batteryLabel, lv_color_hex(kForeground),
                              LV_PART_MAIN);
  lv_label_set_text(_batteryLabel, "--%");

  _dayLabel = addInfoCard(parent, 0, "Dia", &lv_font_montserrat_22);
  _monthLabel = addInfoCard(parent, 1, "Mes", &lv_font_montserrat_16);
  _yearLabel = addInfoCard(parent, 2, "Ano", &lv_font_montserrat_22);

  lv_obj_t* back = addLabel(parent, LV_SYMBOL_LEFT " GitHub",
                            &lv_font_montserrat_12, kMuted, 0, 0);
  lv_obj_align(back, LV_ALIGN_TOP_RIGHT, -kMargin, 248);
}

void ClockScreen::tick(uint32_t nowMs) {
  if (_status == nullptr) {
    return;
  }
  if (_lastTickMs != 0 && (nowMs - _lastTickMs) < kRefreshIntervalMs) {
    return;
  }
  _lastTickMs = nowMs;

  const time_t now = time(nullptr);
  if (now < kFirstValidTime) {
    if (_hasValidTime) {
      _hasValidTime = false;
      lv_label_set_text(_status, "Aguardando NTP");
    }
    return;
  }

  if (!_hasValidTime) {
    _hasValidTime = true;
    lv_label_set_text(_status, "BRT (UTC-3)");
  }

  if (now == _lastRenderedEpoch) {
    return;
  }
  _lastRenderedEpoch = now;

  struct tm localTime;
  localtime_r(&now, &localTime);
  updateDateTime(localTime);
}

void ClockScreen::updateDateTime(const struct tm& localTime) {
  if (_timeLabel != nullptr) {
    lv_label_set_text_fmt(_timeLabel, "%02d:%02d:%02d", localTime.tm_hour,
                          localTime.tm_min, localTime.tm_sec);
  }
  if (_weekdayLabel != nullptr && localTime.tm_wday >= 0 &&
      localTime.tm_wday < 7) {
    lv_label_set_text(_weekdayLabel, kWeekdays[localTime.tm_wday]);
  }
  if (_dayLabel != nullptr) {
    lv_label_set_text_fmt(_dayLabel, "%02d", localTime.tm_mday);
  }
  if (_monthLabel != nullptr && localTime.tm_mon >= 0 &&
      localTime.tm_mon < 12) {
    lv_label_set_text(_monthLabel, kMonths[localTime.tm_mon]);
  }
  if (_yearLabel != nullptr) {
    lv_label_set_text_fmt(_yearLabel, "%04d", localTime.tm_year + 1900);
  }
}

void ClockScreen::updateBattery(bool visible, uint8_t percent, bool isLow) {
  if (_batteryBadge == nullptr || _batteryFill == nullptr ||
      _batteryLabel == nullptr) {
    return;
  }

  if (!visible) {
    lv_obj_add_flag(_batteryBadge, LV_OBJ_FLAG_HIDDEN);
    return;
  }

  lv_obj_remove_flag(_batteryBadge, LV_OBJ_FLAG_HIDDEN);
  const uint8_t clamped = (percent > 100) ? 100 : percent;
  const int32_t fillW = (static_cast<int32_t>(clamped) * 16 + 50) / 100;
  lv_obj_set_width(_batteryFill, fillW > 0 ? fillW : 1);

  uint32_t colorHex = 0x2ECC71;
  if (isLow || clamped <= 15) {
    colorHex = 0xFF5555;
  } else if (clamped <= 30) {
    colorHex = 0xF1C40F;
  }
  lv_obj_set_style_bg_color(_batteryFill, lv_color_hex(colorHex), LV_PART_MAIN);
  lv_obj_set_style_text_color(
      _batteryLabel,
      lv_color_hex((isLow || clamped <= 15) ? 0xFF6B6B : kForeground),
      LV_PART_MAIN);

  char buf[8];
  snprintf(buf, sizeof(buf), "%u%%", static_cast<unsigned>(clamped));
  lv_label_set_text(_batteryLabel, buf);
}
