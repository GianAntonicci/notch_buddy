#include "screens/chatgpt_screen.h"

#include <stdio.h>
#include <time.h>

#include "assets/chatgpt_icon.h"
#include "config/display_config.h"

namespace {

constexpr uint32_t kBg = 0x000000;
constexpr uint32_t kCardBg = 0x111820;
constexpr uint32_t kModalBg = 0x0D141C;
constexpr uint32_t kTrackColor = 0x1E2936;
constexpr uint32_t kForeground = 0xF0F6FC;
constexpr uint32_t kMuted = 0x8B98A8;
constexpr uint32_t kGreen = 0x10A37F;
constexpr uint32_t kYellow = 0xF59E0B;
constexpr uint32_t kRed = 0xEF4444;

constexpr int32_t kMargin = 20;
constexpr int32_t kArcSize = 114;
constexpr uint32_t kCountdownIntervalMs = 1000;
constexpr time_t kFirstValidTime = 1704067200;

uint32_t colorForPercent(uint8_t percent) {
  if (percent > 50) {
    return kGreen;
  }
  if (percent >= 20) {
    return kYellow;
  }
  return kRed;
}

lv_obj_t* addLabel(lv_obj_t* parent, const char* text, const lv_font_t* font,
                   uint32_t color, int32_t x, int32_t y) {
  lv_obj_t* label = lv_label_create(parent);
  lv_label_set_text(label, text);
  lv_obj_set_style_text_font(label, font, LV_PART_MAIN);
  lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN);
  lv_obj_set_pos(label, x, y);
  return label;
}

void formatCompactCount(uint64_t value, char* buf, size_t size) {
  if (value >= 1000000ULL) {
    const double m = static_cast<double>(value) / 1000000.0;
    if (m >= 10.0) {
      snprintf(buf, size, "%.1fM", m);
    } else {
      snprintf(buf, size, "%.2fM", m);
    }
  } else if (value >= 1000ULL) {
    const double k = static_cast<double>(value) / 1000.0;
    snprintf(buf, size, "%.1fK", k);
  } else {
    snprintf(buf, size, "%llu", static_cast<unsigned long long>(value));
  }
}

void formatCountdown(int64_t resetAt, char* buf, size_t size) {
  if (resetAt <= 0) {
    snprintf(buf, size, "N/D");
    return;
  }
  const time_t now = time(nullptr);
  if (now < kFirstValidTime) {
    snprintf(buf, size, "--:--");
    return;
  }
  const int64_t diff = resetAt - static_cast<int64_t>(now);
  if (diff <= 0) {
    snprintf(buf, size, "Renovando");
    return;
  }
  const uint32_t days = static_cast<uint32_t>(diff / 86400);
  const uint32_t hours = static_cast<uint32_t>((diff % 86400) / 3600);
  const uint32_t mins = static_cast<uint32_t>((diff % 3600) / 60);
  const uint32_t secs = static_cast<uint32_t>(diff % 60);

  if (days > 0) {
    snprintf(buf, size, "%lud %luh", static_cast<unsigned long>(days),
             static_cast<unsigned long>(hours));
  } else if (hours > 0) {
    snprintf(buf, size, "%luh %02lum", static_cast<unsigned long>(hours),
             static_cast<unsigned long>(mins));
  } else {
    snprintf(buf, size, "%lum %02lus", static_cast<unsigned long>(mins),
             static_cast<unsigned long>(secs));
  }
}

void formatUpdatedTime(int64_t epoch, char* buf, size_t size) {
  if (epoch <= 0) {
    snprintf(buf, size, "Atual. --:--");
    return;
  }
  const time_t t = static_cast<time_t>(epoch);
  struct tm localTime;
  localtime_r(&t, &localTime);
  snprintf(buf, size, "Atual. %02d:%02d", localTime.tm_hour, localTime.tm_min);
}

const char* shortStatusText(ChatGPTStatus status, bool stale) {
  if (stale && status != ChatGPTStatus::Ok) {
    return "Cache";
  }
  switch (status) {
    case ChatGPTStatus::Loading:
      return "Conectando";
    case ChatGPTStatus::Ok:
      return "Online";
    case ChatGPTStatus::Offline:
      return "Offline";
    case ChatGPTStatus::NotConfigured:
      return "Nao config.";
    case ChatGPTStatus::AuthFailed:
      return "Token inv.";
    case ChatGPTStatus::CodexMissing:
      return "Sem Codex";
    case ChatGPTStatus::CodexAuthRequired:
      return "Sem login";
    case ChatGPTStatus::RequestFailed:
      return "Indisponivel";
  }
  return "N/D";
}

uint32_t statusDotColor(ChatGPTStatus status, bool stale) {
  if (status == ChatGPTStatus::Ok && !stale) {
    return kGreen;
  }
  if (stale || status == ChatGPTStatus::Loading) {
    return kYellow;
  }
  return kRed;
}

lv_obj_t* createGaugeArc(lv_obj_t* parent, int32_t centerX, int32_t centerY) {
  lv_obj_t* arc = lv_arc_create(parent);
  lv_obj_set_size(arc, kArcSize, kArcSize);
  lv_obj_set_pos(arc, centerX - kArcSize / 2, centerY - kArcSize / 2);
  lv_arc_set_rotation(arc, 135);
  lv_arc_set_bg_angles(arc, 0, 270);
  lv_arc_set_range(arc, 0, 100);
  lv_arc_set_value(arc, 0);
  lv_obj_remove_style(arc, nullptr, LV_PART_KNOB);
  lv_obj_clear_flag(arc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_color(arc, lv_color_hex(kBg), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(arc, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_width(arc, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_all(arc, 0, LV_PART_MAIN);
  lv_obj_set_style_arc_width(arc, 10, LV_PART_MAIN);
  lv_obj_set_style_arc_width(arc, 10, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(arc, lv_color_hex(kTrackColor), LV_PART_MAIN);
  lv_obj_set_style_arc_color(arc, lv_color_hex(kGreen), LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
  lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
  return arc;
}

}  // namespace

void ChatGPTScreen::animArcValueCb(void* obj, int32_t value) {
  lv_arc_set_value(static_cast<lv_obj_t*>(obj), value);
}

void ChatGPTScreen::onToggleDetails(lv_event_t* event) {
  auto* self = static_cast<ChatGPTScreen*>(lv_event_get_user_data(event));
  if (self == nullptr || self->_detailsModal == nullptr) {
    return;
  }
  self->_detailsVisible = !self->_detailsVisible;
  if (self->_detailsVisible) {
    self->updateDetailsModal();
    lv_obj_clear_flag(self->_detailsModal, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(self->_detailsModal, LV_OBJ_FLAG_HIDDEN);
  }
}

void ChatGPTScreen::create(lv_obj_t* parent) {
  if (parent == nullptr) {
    return;
  }

  lv_obj_set_style_bg_color(parent, lv_color_hex(kBg), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, LV_PART_MAIN);

  // Header
  lv_obj_t* icon = lv_image_create(parent);
  lv_image_set_src(icon, &assets::kChatGPTIcon);
  lv_obj_set_pos(icon, kMargin, 14);

  _planLabel =
      addLabel(parent, "ChatGPT Plus", &lv_font_montserrat_20, kForeground, 60, 19);

  _statusLabel =
      addLabel(parent, "Conectando", &lv_font_montserrat_12, kMuted, 0, 0);
  lv_obj_align(_statusLabel, LV_ALIGN_TOP_RIGHT, -kMargin, 22);

  _statusDot = lv_obj_create(parent);
  lv_obj_remove_style_all(_statusDot);
  lv_obj_set_size(_statusDot, 9, 9);
  lv_obj_set_style_radius(_statusDot, 5, LV_PART_MAIN);
  lv_obj_set_style_bg_color(_statusDot, lv_color_hex(kYellow), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(_statusDot, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_align_to(_statusDot, _statusLabel, LV_ALIGN_OUT_LEFT_MID, -6, 0);

  // Center gauges (clickable area opens details without blocking swipes)
  constexpr int32_t kLeftCenterX = 128;
  constexpr int32_t kRightCenterX = 328;
  constexpr int32_t kGaugeCenterY = 132;

  lv_obj_t* gaugeTapZone = lv_obj_create(parent);
  lv_obj_remove_style_all(gaugeTapZone);
  lv_obj_set_size(gaugeTapZone, display_config::kWidth - 2 * kMargin, 148);
  lv_obj_set_pos(gaugeTapZone, kMargin, 58);
  lv_obj_clear_flag(gaugeTapZone, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(gaugeTapZone, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(gaugeTapZone, onToggleDetails, LV_EVENT_SHORT_CLICKED, this);

  // Left: 5 HORAS
  lv_obj_t* leftTitle =
      addLabel(parent, "5 HORAS", &lv_font_montserrat_12, kMuted, 0, 0);
  lv_obj_set_pos(leftTitle, kLeftCenterX - 28, 56);
  _fiveHourArc = createGaugeArc(parent, kLeftCenterX, kGaugeCenterY);

  _fiveHourPct =
      addLabel(parent, "N/D", &lv_font_montserrat_22, kForeground, 0, 0);
  lv_obj_align_to(_fiveHourPct, _fiveHourArc, LV_ALIGN_CENTER, 0, -4);

  _fiveHourReset =
      addLabel(parent, "N/D", &lv_font_montserrat_12, kMuted, 0, 0);
  lv_obj_align_to(_fiveHourReset, _fiveHourArc, LV_ALIGN_BOTTOM_MID, 0, 6);

  // Right: SEMANAL
  lv_obj_t* rightTitle =
      addLabel(parent, "SEMANAL", &lv_font_montserrat_12, kMuted, 0, 0);
  lv_obj_set_pos(rightTitle, kRightCenterX - 30, 56);
  _weeklyArc = createGaugeArc(parent, kRightCenterX, kGaugeCenterY);

  _weeklyPct =
      addLabel(parent, "N/D", &lv_font_montserrat_22, kForeground, 0, 0);
  lv_obj_align_to(_weeklyPct, _weeklyArc, LV_ALIGN_CENTER, 0, -4);

  _weeklyReset =
      addLabel(parent, "N/D", &lv_font_montserrat_12, kMuted, 0, 0);
  lv_obj_align_to(_weeklyReset, _weeklyArc, LV_ALIGN_BOTTOM_MID, 0, 6);

  // Footer strip (also clickable for token details)
  lv_obj_t* footer = lv_obj_create(parent);
  lv_obj_remove_style_all(footer);
  lv_obj_set_size(footer, display_config::kWidth - 2 * kMargin, 48);
  lv_obj_set_pos(footer, kMargin, 214);
  lv_obj_clear_flag(footer, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(footer, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_color(footer, lv_color_hex(kCardBg), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(footer, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_radius(footer, 10, LV_PART_MAIN);
  lv_obj_add_event_cb(footer, onToggleDetails, LV_EVENT_SHORT_CLICKED, this);

  _footerToday = addLabel(footer, "Hoje (local): N/D", &lv_font_montserrat_12,
                          kForeground, 12, 8);
  _footerWeek = addLabel(footer, "Semana (local): N/D", &lv_font_montserrat_12,
                         kMuted, 12, 26);
  _footerUpdated =
      addLabel(footer, "Atual. --:--", &lv_font_montserrat_12, kMuted, 0, 0);
  lv_obj_align(_footerUpdated, LV_ALIGN_RIGHT_MID, -12, 0);

  // Details overlay modal (hidden by default)
  _detailsModal = lv_obj_create(parent);
  lv_obj_remove_style_all(_detailsModal);
  lv_obj_set_size(_detailsModal, display_config::kWidth - 2 * kMargin, 174);
  lv_obj_set_pos(_detailsModal, kMargin, 54);
  lv_obj_clear_flag(_detailsModal, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(_detailsModal, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_color(_detailsModal, lv_color_hex(kModalBg), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(_detailsModal, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_border_color(_detailsModal, lv_color_hex(kGreen), LV_PART_MAIN);
  lv_obj_set_style_border_width(_detailsModal, 1, LV_PART_MAIN);
  lv_obj_set_style_radius(_detailsModal, 12, LV_PART_MAIN);
  lv_obj_add_event_cb(_detailsModal, onToggleDetails, LV_EVENT_SHORT_CLICKED, this);

  addLabel(_detailsModal, "Detalhes de Consumo (Tokens Locais)",
           &lv_font_montserrat_14, kGreen, 14, 14);
  _detailsTodayLine =
      addLabel(_detailsModal, "Hoje: --", &lv_font_montserrat_12, kForeground, 14, 48);
  _detailsWeekLine =
      addLabel(_detailsModal, "Semana: --", &lv_font_montserrat_12, kForeground, 14, 82);
  _detailsMetaLine =
      addLabel(_detailsModal, "Escopo: --", &lv_font_montserrat_12, kMuted, 14, 118);
  addLabel(_detailsModal, "Toque para fechar", &lv_font_montserrat_12, kMuted,
           14, 146);
  lv_obj_add_flag(_detailsModal, LV_OBJ_FLAG_HIDDEN);
}

void ChatGPTScreen::animateArc(lv_obj_t* arc, int32_t targetValue) {
  if (arc == nullptr) {
    return;
  }
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, arc);
  lv_anim_set_exec_cb(&a, animArcValueCb);
  lv_anim_set_duration(&a, 450);
  lv_anim_set_values(&a, lv_arc_get_value(arc), targetValue);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_start(&a);
}

void ChatGPTScreen::update(const ChatGPTSnapshot& snapshot) {
  _lastSnapshot = snapshot;
  if (_statusLabel == nullptr) {
    return;
  }

  const bool stale = snapshot.hasData &&
                     (snapshot.data.stale || snapshot.status != ChatGPTStatus::Ok);
  lv_label_set_text(_statusLabel, shortStatusText(snapshot.status, stale));
  lv_obj_align(_statusLabel, LV_ALIGN_TOP_RIGHT, -kMargin, 22);
  lv_obj_set_style_bg_color(
      _statusDot, lv_color_hex(statusDotColor(snapshot.status, stale)),
      LV_PART_MAIN);
  lv_obj_align_to(_statusDot, _statusLabel, LV_ALIGN_OUT_LEFT_MID, -6, 0);

  if (!snapshot.hasData) {
    return;
  }

  const ChatGPTUsageData& d = snapshot.data;
  if (d.plan[0] != '\0') {
    lv_label_set_text_fmt(_planLabel, "ChatGPT %s", d.plan);
  } else {
    lv_label_set_text(_planLabel, "ChatGPT");
  }

  if (d.hasFiveHour) {
    lv_obj_set_style_arc_color(
        _fiveHourArc, lv_color_hex(colorForPercent(d.fiveHourRemaining)),
        LV_PART_INDICATOR);
    animateArc(_fiveHourArc, d.fiveHourRemaining);
    lv_label_set_text_fmt(_fiveHourPct, "%u%%",
                          static_cast<unsigned>(d.fiveHourRemaining));
  } else {
    animateArc(_fiveHourArc, 0);
    lv_label_set_text(_fiveHourPct, "N/D");
  }
  lv_obj_align_to(_fiveHourPct, _fiveHourArc, LV_ALIGN_CENTER, 0, -4);

  if (d.hasWeekly) {
    lv_obj_set_style_arc_color(
        _weeklyArc, lv_color_hex(colorForPercent(d.weeklyRemaining)),
        LV_PART_INDICATOR);
    animateArc(_weeklyArc, d.weeklyRemaining);
    lv_label_set_text_fmt(_weeklyPct, "%u%%",
                          static_cast<unsigned>(d.weeklyRemaining));
  } else {
    animateArc(_weeklyArc, 0);
    lv_label_set_text(_weeklyPct, "N/D");
  }
  lv_obj_align_to(_weeklyPct, _weeklyArc, LV_ALIGN_CENTER, 0, -4);

  char todayStr[20];
  char weekStr[20];
  char updStr[24];
  formatCompactCount(d.tokensToday, todayStr, sizeof(todayStr));
  formatCompactCount(d.tokensWeek, weekStr, sizeof(weekStr));
  formatUpdatedTime(d.updatedAt, updStr, sizeof(updStr));

  lv_label_set_text_fmt(_footerToday, "Hoje (local): %s", todayStr);
  lv_label_set_text_fmt(_footerWeek, "Semana (local): %s", weekStr);
  lv_label_set_text(_footerUpdated, updStr);
  lv_obj_align(_footerUpdated, LV_ALIGN_RIGHT_MID, -12, 0);

  updateCountdowns();
  if (_detailsVisible) {
    updateDetailsModal();
  }
}

void ChatGPTScreen::updateCountdowns() {
  if (_fiveHourReset == nullptr || _weeklyReset == nullptr) {
    return;
  }

  char fhBuf[24];
  char wkBuf[24];
  if (_lastSnapshot.hasData && _lastSnapshot.data.hasFiveHour) {
    formatCountdown(_lastSnapshot.data.fiveHourResetAt, fhBuf, sizeof(fhBuf));
  } else {
    snprintf(fhBuf, sizeof(fhBuf), "N/D");
  }
  if (_lastSnapshot.hasData && _lastSnapshot.data.hasWeekly) {
    formatCountdown(_lastSnapshot.data.weeklyResetAt, wkBuf, sizeof(wkBuf));
  } else {
    snprintf(wkBuf, sizeof(wkBuf), "N/D");
  }

  lv_label_set_text(_fiveHourReset, fhBuf);
  lv_obj_align_to(_fiveHourReset, _fiveHourArc, LV_ALIGN_BOTTOM_MID, 0, 6);
  lv_label_set_text(_weeklyReset, wkBuf);
  lv_obj_align_to(_weeklyReset, _weeklyArc, LV_ALIGN_BOTTOM_MID, 0, 6);
}

void ChatGPTScreen::updateDetailsModal() {
  if (!_lastSnapshot.hasData) {
    lv_label_set_text(_detailsTodayLine, "Hoje: N/D");
    lv_label_set_text(_detailsWeekLine, "Semana: N/D");
    lv_label_set_text(_detailsMetaLine, "Sem dados recebidos do servidor.");
    return;
  }

  const ChatGPTUsageData& d = _lastSnapshot.data;
  char tIn[16], tOut[16], tReas[16];
  char wIn[16], wOut[16], wReas[16];
  formatCompactCount(d.todayInput, tIn, sizeof(tIn));
  formatCompactCount(d.todayOutput, tOut, sizeof(tOut));
  formatCompactCount(d.todayReasoning, tReas, sizeof(tReas));
  formatCompactCount(d.weekInput, wIn, sizeof(wIn));
  formatCompactCount(d.weekOutput, wOut, sizeof(wOut));
  formatCompactCount(d.weekReasoning, wReas, sizeof(wReas));

  lv_label_set_text_fmt(_detailsTodayLine,
                        "Hoje: In %s | Out %s | Racioc. %s", tIn, tOut, tReas);
  lv_label_set_text_fmt(_detailsWeekLine,
                        "Semana: In %s | Out %s | Racioc. %s", wIn, wOut, wReas);
  lv_label_set_text_fmt(
      _detailsMetaLine, "Escopo limite: %s | Tokens: %s%s",
      d.limitScope[0] ? d.limitScope : "N/D",
      d.tokenScope[0] ? d.tokenScope : "local",
      d.stale ? " (desatualizado)" : "");
}

void ChatGPTScreen::tick(uint32_t nowMs) {
  if (_lastTickMs != 0 && (nowMs - _lastTickMs) < kCountdownIntervalMs) {
    return;
  }
  _lastTickMs = nowMs;
  updateCountdowns();
}
