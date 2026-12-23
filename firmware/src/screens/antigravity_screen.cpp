#include "screens/antigravity_screen.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "assets/gemini_icon.h"
#include "config/display_config.h"

namespace {

constexpr uint32_t kBg = 0x000000;
constexpr uint32_t kCardBg = 0x111824;
constexpr uint32_t kModalBg = 0x0D131F;
constexpr uint32_t kPillBg = 0x151D2B;
constexpr uint32_t kTrackColor = 0x1E293B;
constexpr uint32_t kForeground = 0xF0F6FC;
constexpr uint32_t kMuted = 0x8B98A8;
constexpr uint32_t kBlue = 0x4285F4;
constexpr uint32_t kPurple = 0xA142F4;
constexpr uint32_t kCyan = 0x24C1E0;
constexpr uint32_t kYellow = 0xF59E0B;
constexpr uint32_t kRed = 0xEF4444;

constexpr int32_t kMargin = 18;
constexpr int32_t kArcSize = 104;
constexpr uint32_t kCountdownIntervalMs = 1000;
constexpr time_t kFirstValidTime = 1704067200;

uint32_t colorForPercent(uint8_t percent, uint32_t healthyColor) {
  if (percent > 50) {
    return healthyColor;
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
    snprintf(buf, size, m >= 10.0 ? "%.1fM" : "%.2fM", m);
  } else if (value >= 1000ULL) {
    const double k = static_cast<double>(value) / 1000.0;
    snprintf(buf, size, "%.1fK", k);
  } else {
    snprintf(buf, size, "%llu", static_cast<unsigned long long>(value));
  }
}

void formatWindowTitle(uint32_t windowMinutes, char* buf, size_t size) {
  if (windowMinutes == 0) {
    snprintf(buf, size, "LIMITE");
  } else if (windowMinutes <= 360) {
    snprintf(buf, size, "%lu HORAS",
             static_cast<unsigned long>(windowMinutes / 60));
  } else if (windowMinutes <= 1500) {
    snprintf(buf, size, "DIARIO");
  } else if (windowMinutes >= 8640 && windowMinutes <= 11520) {
    snprintf(buf, size, "SEMANAL");
  } else {
    snprintf(buf, size, "%lud",
             static_cast<unsigned long>(windowMinutes / 1440));
  }
}

void formatCountdown(int64_t resetAt, char* buf, size_t size) {
  if (resetAt <= 0) {
    snprintf(buf, size, "Cheio / N/D");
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

const char* shortStatusText(AntigravityStatus status, bool stale) {
  if (stale && status != AntigravityStatus::Ok) {
    return "Cache";
  }
  switch (status) {
    case AntigravityStatus::Loading:
      return "Conectando";
    case AntigravityStatus::Ok:
      return "Online";
    case AntigravityStatus::Offline:
      return "Offline";
    case AntigravityStatus::NotConfigured:
      return "Nao config.";
    case AntigravityStatus::AuthFailed:
      return "Token inv.";
    case AntigravityStatus::CliMissing:
      return "Sem CLI";
    case AntigravityStatus::AccountAuthRequired:
      return "Sem login";
    case AntigravityStatus::RequestFailed:
      return "Indisponivel";
  }
  return "N/D";
}

uint32_t statusDotColor(AntigravityStatus status, bool stale) {
  if (status == AntigravityStatus::Ok && !stale) {
    return kCyan;
  }
  if (stale || status == AntigravityStatus::Loading) {
    return kYellow;
  }
  return kRed;
}

lv_obj_t* createGaugeArc(lv_obj_t* parent, int32_t centerX, int32_t centerY,
                         uint32_t indicatorColor) {
  lv_obj_t* arc = lv_arc_create(parent);
  lv_obj_set_size(arc, kArcSize, kArcSize);
  lv_obj_set_pos(arc, centerX - kArcSize / 2, centerY - kArcSize / 2);
  lv_arc_set_rotation(arc, 135);
  lv_arc_set_bg_angles(arc, 0, 270);
  lv_arc_set_range(arc, 0, 100);
  lv_arc_set_value(arc, 0);
  lv_obj_remove_style(arc, nullptr, LV_PART_KNOB);
  lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_color(arc, lv_color_hex(kBg), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(arc, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_width(arc, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_all(arc, 0, LV_PART_MAIN);
  lv_obj_set_style_arc_width(arc, 9, LV_PART_MAIN);
  lv_obj_set_style_arc_width(arc, 9, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(arc, lv_color_hex(kTrackColor), LV_PART_MAIN);
  lv_obj_set_style_arc_color(arc, lv_color_hex(indicatorColor),
                             LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
  lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
  return arc;
}

lv_obj_t* createNavButton(lv_obj_t* parent, const char* symbol, int32_t x,
                          int32_t y, lv_event_cb_t cb, void* userData) {
  lv_obj_t* btn = lv_obj_create(parent);
  lv_obj_remove_style_all(btn);
  lv_obj_set_size(btn, 34, 24);
  lv_obj_set_pos(btn, x, y);
  lv_obj_remove_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_color(btn, lv_color_hex(kPillBg), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_radius(btn, 8, LV_PART_MAIN);
  lv_obj_add_event_cb(btn, cb, LV_EVENT_SHORT_CLICKED, userData);

  lv_obj_t* lbl = lv_label_create(btn);
  lv_label_set_text(lbl, symbol);
  lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, LV_PART_MAIN);
  lv_obj_set_style_text_color(lbl, lv_color_hex(kCyan), LV_PART_MAIN);
  lv_obj_center(lbl);
  return btn;
}

}  // namespace

void AntigravityScreen::animArcValueCb(void* obj, int32_t value) {
  lv_arc_set_value(static_cast<lv_obj_t*>(obj), value);
}

void AntigravityScreen::onPrevGroup(lv_event_t* event) {
  auto* self = static_cast<AntigravityScreen*>(lv_event_get_user_data(event));
  if (self == nullptr || !self->_lastSnapshot.hasData ||
      self->_lastSnapshot.data.groupCount <= 1) {
    return;
  }
  const uint8_t count = self->_lastSnapshot.data.groupCount;
  self->_selectedGroup = (self->_selectedGroup + count - 1) % count;
  self->renderSelectedGroup();
}

void AntigravityScreen::onNextGroup(lv_event_t* event) {
  auto* self = static_cast<AntigravityScreen*>(lv_event_get_user_data(event));
  if (self == nullptr || !self->_lastSnapshot.hasData ||
      self->_lastSnapshot.data.groupCount <= 1) {
    return;
  }
  const uint8_t count = self->_lastSnapshot.data.groupCount;
  self->_selectedGroup = (self->_selectedGroup + 1) % count;
  self->renderSelectedGroup();
}

void AntigravityScreen::onToggleDetails(lv_event_t* event) {
  auto* self = static_cast<AntigravityScreen*>(lv_event_get_user_data(event));
  if (self == nullptr || self->_detailsModal == nullptr) {
    return;
  }
  self->_detailsVisible = !self->_detailsVisible;
  if (self->_detailsVisible) {
    self->updateDetailsModal();
    lv_obj_remove_flag(self->_detailsModal, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(self->_detailsModal, LV_OBJ_FLAG_HIDDEN);
  }
}

void AntigravityScreen::create(lv_obj_t* parent) {
  if (parent == nullptr) {
    return;
  }

  lv_obj_set_style_bg_color(parent, lv_color_hex(kBg), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, LV_PART_MAIN);

  // Header
  lv_obj_t* icon = lv_image_create(parent);
  lv_image_set_src(icon, &assets::kGeminiIcon);
  lv_obj_set_pos(icon, kMargin, 10);

  addLabel(parent, "Antigravity", &lv_font_montserrat_16, kForeground, 56, 11);
  _planLabel =
      addLabel(parent, "Conta Google", &lv_font_montserrat_12, kPurple, 56, 29);

  _statusLabel =
      addLabel(parent, "Conectando", &lv_font_montserrat_12, kMuted, 0, 0);
  lv_obj_align(_statusLabel, LV_ALIGN_TOP_RIGHT, -kMargin, 18);

  _statusDot = lv_obj_create(parent);
  lv_obj_remove_style_all(_statusDot);
  lv_obj_set_size(_statusDot, 9, 9);
  lv_obj_set_style_radius(_statusDot, 5, LV_PART_MAIN);
  lv_obj_set_style_bg_color(_statusDot, lv_color_hex(kYellow), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(_statusDot, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_align_to(_statusDot, _statusLabel, LV_ALIGN_OUT_LEFT_MID, -6, 0);

  // Model Group Selector (touch buttons, no internal horizontal swipe)
  _prevBtn = createNavButton(parent, LV_SYMBOL_LEFT, kMargin, 48, onPrevGroup,
                             this);
  _nextBtn = createNavButton(parent, LV_SYMBOL_RIGHT,
                             display_config::kWidth - kMargin - 34, 48,
                             onNextGroup, this);

  lv_obj_t* groupPill = lv_obj_create(parent);
  lv_obj_remove_style_all(groupPill);
  lv_obj_set_size(groupPill, display_config::kWidth - 2 * kMargin - 80, 24);
  lv_obj_set_pos(groupPill, kMargin + 40, 48);
  lv_obj_remove_flag(groupPill, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(groupPill, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_color(groupPill, lv_color_hex(kPillBg), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(groupPill, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_radius(groupPill, 8, LV_PART_MAIN);
  lv_obj_add_event_cb(groupPill, onNextGroup, LV_EVENT_SHORT_CLICKED, this);

  _groupLabel = lv_label_create(groupPill);
  lv_label_set_text(_groupLabel, "Aguardando grupos...");
  lv_obj_set_style_text_font(_groupLabel, &lv_font_montserrat_12, LV_PART_MAIN);
  lv_obj_set_style_text_color(_groupLabel, lv_color_hex(kForeground),
                              LV_PART_MAIN);
  lv_obj_set_width(_groupLabel, display_config::kWidth - 2 * kMargin - 96);
  lv_label_set_long_mode(_groupLabel, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_align(_groupLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
  lv_obj_center(_groupLabel);

  // Center gauges (clickable area opens details without blocking swipes)
  constexpr int32_t kLeftCenterX = 128;
  constexpr int32_t kRightCenterX = 328;
  constexpr int32_t kGaugeCenterY = 146;

  lv_obj_t* gaugeTapZone = lv_obj_create(parent);
  lv_obj_remove_style_all(gaugeTapZone);
  lv_obj_set_size(gaugeTapZone, display_config::kWidth - 2 * kMargin, 134);
  lv_obj_set_pos(gaugeTapZone, kMargin, 78);
  lv_obj_remove_flag(gaugeTapZone, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(gaugeTapZone, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(gaugeTapZone, onToggleDetails, LV_EVENT_SHORT_CLICKED,
                      this);

  // Left gauge (short-term window)
  _leftTitle = addLabel(parent, "5 HORAS", &lv_font_montserrat_12, kMuted,
                        kLeftCenterX - 28, 78);
  _leftArc = createGaugeArc(parent, kLeftCenterX, kGaugeCenterY, kCyan);
  _leftPct = addLabel(parent, "N/D", &lv_font_montserrat_22, kForeground, 0, 0);
  lv_obj_align_to(_leftPct, _leftArc, LV_ALIGN_CENTER, 0, -4);
  _leftReset = addLabel(parent, "N/D", &lv_font_montserrat_12, kMuted, 0, 0);
  lv_obj_align_to(_leftReset, _leftArc, LV_ALIGN_BOTTOM_MID, 0, 4);

  // Right gauge (weekly window)
  _rightTitle = addLabel(parent, "SEMANAL", &lv_font_montserrat_12, kMuted,
                         kRightCenterX - 30, 78);
  _rightArc = createGaugeArc(parent, kRightCenterX, kGaugeCenterY, kBlue);
  _rightPct =
      addLabel(parent, "N/D", &lv_font_montserrat_22, kForeground, 0, 0);
  lv_obj_align_to(_rightPct, _rightArc, LV_ALIGN_CENTER, 0, -4);
  _rightReset = addLabel(parent, "N/D", &lv_font_montserrat_12, kMuted, 0, 0);
  lv_obj_align_to(_rightReset, _rightArc, LV_ALIGN_BOTTOM_MID, 0, 4);

  // Footer
  lv_obj_t* footer = lv_obj_create(parent);
  lv_obj_remove_style_all(footer);
  lv_obj_set_size(footer, display_config::kWidth - 2 * kMargin, 46);
  lv_obj_set_pos(footer, kMargin, 218);
  lv_obj_remove_flag(footer, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(footer, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_color(footer, lv_color_hex(kCardBg), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(footer, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_radius(footer, 10, LV_PART_MAIN);
  lv_obj_add_event_cb(footer, onToggleDetails, LV_EVENT_SHORT_CLICKED, this);

  _footerToday = addLabel(footer, "Hoje (local): N/D", &lv_font_montserrat_12,
                          kForeground, 12, 7);
  _footerWeek = addLabel(footer, "Semana (local): N/D", &lv_font_montserrat_12,
                         kMuted, 12, 25);
  _footerUpdated =
      addLabel(footer, "Atual. --:--", &lv_font_montserrat_12, kMuted, 0, 0);
  lv_obj_align(_footerUpdated, LV_ALIGN_RIGHT_MID, -12, 0);

  // Details overlay modal
  _detailsModal = lv_obj_create(parent);
  lv_obj_remove_style_all(_detailsModal);
  lv_obj_set_size(_detailsModal, display_config::kWidth - 2 * kMargin, 182);
  lv_obj_set_pos(_detailsModal, kMargin, 50);
  lv_obj_remove_flag(_detailsModal, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(_detailsModal, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_color(_detailsModal, lv_color_hex(kModalBg), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(_detailsModal, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_border_color(_detailsModal, lv_color_hex(kBlue),
                                LV_PART_MAIN);
  lv_obj_set_style_border_width(_detailsModal, 1, LV_PART_MAIN);
  lv_obj_set_style_radius(_detailsModal, 12, LV_PART_MAIN);
  lv_obj_add_event_cb(_detailsModal, onToggleDetails, LV_EVENT_SHORT_CLICKED,
                      this);

  addLabel(_detailsModal, "Detalhes Antigravity / Tokens Locais",
           &lv_font_montserrat_14, kCyan, 14, 12);
  _detailsModelsLine = addLabel(_detailsModal, "Modelos: --",
                                &lv_font_montserrat_12, kForeground, 14, 40);
  lv_obj_set_width(_detailsModelsLine, display_config::kWidth - 2 * kMargin - 28);
  lv_label_set_long_mode(_detailsModelsLine, LV_LABEL_LONG_DOT);

  _detailsExtraLimitsLine = addLabel(_detailsModal, "Cotas extras: N/D",
                                     &lv_font_montserrat_12, kMuted, 14, 70);
  _detailsTokensLine = addLabel(_detailsModal, "Tokens hoje: --",
                                &lv_font_montserrat_12, kForeground, 14, 100);
  _detailsScopeLine = addLabel(_detailsModal, "Escopo: Antigravity | Locais",
                               &lv_font_montserrat_12, kMuted, 14, 130);
  addLabel(_detailsModal, "Toque para fechar", &lv_font_montserrat_12, kPurple,
           14, 156);
  lv_obj_add_flag(_detailsModal, LV_OBJ_FLAG_HIDDEN);
}

void AntigravityScreen::animateArc(lv_obj_t* arc, int32_t targetValue) {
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

void AntigravityScreen::update(const AntigravitySnapshot& snapshot) {
  _lastSnapshot = snapshot;
  if (_statusLabel == nullptr) {
    return;
  }

  const bool stale =
      snapshot.hasData &&
      (snapshot.data.stale || snapshot.status != AntigravityStatus::Ok);
  lv_label_set_text(_statusLabel, shortStatusText(snapshot.status, stale));
  lv_obj_align(_statusLabel, LV_ALIGN_TOP_RIGHT, -kMargin, 18);
  lv_obj_set_style_bg_color(
      _statusDot, lv_color_hex(statusDotColor(snapshot.status, stale)),
      LV_PART_MAIN);
  lv_obj_align_to(_statusDot, _statusLabel, LV_ALIGN_OUT_LEFT_MID, -6, 0);

  if (!snapshot.hasData) {
    return;
  }

  const AntigravityUsageData& d = snapshot.data;
  lv_label_set_text(_planLabel, d.plan[0] != '\0' ? d.plan : "Conta Google");

  if (d.groupCount == 0) {
    _selectedGroup = 0;
  } else if (_selectedGroup >= d.groupCount) {
    _selectedGroup = 0;
  }

  char todayStr[20], weekStr[20], updStr[24];
  formatCompactCount(d.tokensToday, todayStr, sizeof(todayStr));
  formatCompactCount(d.tokensWeek, weekStr, sizeof(weekStr));
  formatUpdatedTime(d.updatedAt, updStr, sizeof(updStr));

  lv_label_set_text_fmt(_footerToday, "Hoje (local): %s", todayStr);
  lv_label_set_text_fmt(_footerWeek, "Semana (local): %s", weekStr);
  lv_label_set_text(_footerUpdated, updStr);
  lv_obj_align(_footerUpdated, LV_ALIGN_RIGHT_MID, -12, 0);

  renderSelectedGroup();
}

void AntigravityScreen::renderSelectedGroup() {
  if (!_lastSnapshot.hasData || _lastSnapshot.data.groupCount == 0) {
    lv_label_set_text(_groupLabel, "Sem grupos disponiveis");
    animateArc(_leftArc, 0);
    animateArc(_rightArc, 0);
    lv_label_set_text(_leftPct, "N/D");
    lv_label_set_text(_rightPct, "N/D");
    lv_obj_align_to(_leftPct, _leftArc, LV_ALIGN_CENTER, 0, -4);
    lv_obj_align_to(_rightPct, _rightArc, LV_ALIGN_CENTER, 0, -4);
    updateCountdowns();
    return;
  }

  const AntigravityGroup& g = _lastSnapshot.data.groups[_selectedGroup];
  if (_lastSnapshot.data.groupCount > 1) {
    lv_label_set_text_fmt(_groupLabel, "%s (%u/%u)", g.name,
                          static_cast<unsigned>(_selectedGroup + 1),
                          static_cast<unsigned>(_lastSnapshot.data.groupCount));
  } else {
    lv_label_set_text(_groupLabel, g.name);
  }

  // Left: shortest window; Right: longest/weekly window if >= 2 limits.
  if (g.limitCount >= 1 && g.limits[0].valid) {
    char titleBuf[20];
    formatWindowTitle(g.limits[0].windowMinutes, titleBuf, sizeof(titleBuf));
    lv_label_set_text(_leftTitle, titleBuf);
    lv_obj_set_style_arc_color(
        _leftArc,
        lv_color_hex(colorForPercent(g.limits[0].remainingPercent, kCyan)),
        LV_PART_INDICATOR);
    animateArc(_leftArc, g.limits[0].remainingPercent);
    lv_label_set_text_fmt(_leftPct, "%u%%",
                          static_cast<unsigned>(g.limits[0].remainingPercent));
  } else {
    lv_label_set_text(_leftTitle, "CURTO PRAZO");
    animateArc(_leftArc, 0);
    lv_label_set_text(_leftPct, "N/D");
  }
  lv_obj_align_to(_leftPct, _leftArc, LV_ALIGN_CENTER, 0, -4);

  const uint8_t rightIdx = (g.limitCount >= 2) ? (g.limitCount - 1) : 255;
  if (rightIdx < g.limitCount && g.limits[rightIdx].valid) {
    char titleBuf[20];
    formatWindowTitle(g.limits[rightIdx].windowMinutes, titleBuf,
                      sizeof(titleBuf));
    lv_label_set_text(_rightTitle, titleBuf);
    lv_obj_set_style_arc_color(
        _rightArc,
        lv_color_hex(
            colorForPercent(g.limits[rightIdx].remainingPercent, kBlue)),
        LV_PART_INDICATOR);
    animateArc(_rightArc, g.limits[rightIdx].remainingPercent);
    lv_label_set_text_fmt(
        _rightPct, "%u%%",
        static_cast<unsigned>(g.limits[rightIdx].remainingPercent));
  } else {
    lv_label_set_text(_rightTitle, "SEMANAL");
    animateArc(_rightArc, 0);
    lv_label_set_text(_rightPct, "N/D");
  }
  lv_obj_align_to(_rightPct, _rightArc, LV_ALIGN_CENTER, 0, -4);

  updateCountdowns();
  if (_detailsVisible) {
    updateDetailsModal();
  }
}

void AntigravityScreen::updateCountdowns() {
  if (_leftReset == nullptr || _rightReset == nullptr) {
    return;
  }

  char leftBuf[24] = "N/D";
  char rightBuf[24] = "N/D";

  if (_lastSnapshot.hasData && _lastSnapshot.data.groupCount > 0) {
    const AntigravityGroup& g = _lastSnapshot.data.groups[_selectedGroup];
    if (g.limitCount >= 1 && g.limits[0].valid) {
      formatCountdown(g.limits[0].resetAt, leftBuf, sizeof(leftBuf));
    }
    if (g.limitCount >= 2 && g.limits[g.limitCount - 1].valid) {
      formatCountdown(g.limits[g.limitCount - 1].resetAt, rightBuf,
                      sizeof(rightBuf));
    }
  }

  lv_label_set_text(_leftReset, leftBuf);
  lv_obj_align_to(_leftReset, _leftArc, LV_ALIGN_BOTTOM_MID, 0, 4);
  lv_label_set_text(_rightReset, rightBuf);
  lv_obj_align_to(_rightReset, _rightArc, LV_ALIGN_BOTTOM_MID, 0, 4);
}

void AntigravityScreen::updateDetailsModal() {
  if (!_lastSnapshot.hasData) {
    lv_label_set_text(_detailsModelsLine, "Modelos: N/D");
    lv_label_set_text(_detailsExtraLimitsLine, "Sem dados recebidos.");
    lv_label_set_text(_detailsTokensLine, "Tokens locais: N/D");
    return;
  }

  const AntigravityUsageData& d = _lastSnapshot.data;
  if (d.groupCount > 0) {
    const AntigravityGroup& g = d.groups[_selectedGroup];
    lv_label_set_text_fmt(_detailsModelsLine, "Grupo %s: %s", g.name,
                          g.modelsSummary[0] ? g.modelsSummary : "N/D");
    if (g.limitCount >= 3 && g.limits[1].valid) {
      char midTitle[20];
      formatWindowTitle(g.limits[1].windowMinutes, midTitle, sizeof(midTitle));
      lv_label_set_text_fmt(_detailsExtraLimitsLine,
                            "Janela extra (%s): %u%%", midTitle,
                            static_cast<unsigned>(g.limits[1].remainingPercent));
    } else {
      lv_label_set_text(_detailsExtraLimitsLine,
                        "Cotas compartilhadas no grupo selecionado.");
    }
  } else {
    lv_label_set_text(_detailsModelsLine, "Modelos: N/D");
    lv_label_set_text(_detailsExtraLimitsLine, "Nenhum grupo retornado.");
  }

  char tIn[16], tOut[16], tCache[16], tReas[16];
  formatCompactCount(d.todayInput, tIn, sizeof(tIn));
  formatCompactCount(d.todayOutput, tOut, sizeof(tOut));
  formatCompactCount(d.todayCached, tCache, sizeof(tCache));
  formatCompactCount(d.todayReasoning, tReas, sizeof(tReas));

  lv_label_set_text_fmt(_detailsTokensLine,
                        "Hoje: In %s | Out %s | Cache %s | Rac %s", tIn, tOut,
                        tCache, tReas);
  lv_label_set_text_fmt(_detailsScopeLine,
                        "Cotas: Antigravity | Tokens: %s%s",
                        d.tokenScope[0] ? d.tokenScope : "local",
                        d.stale ? " (desatualizado)" : "");
}

void AntigravityScreen::tick(uint32_t nowMs) {
  if (_lastTickMs != 0 && (nowMs - _lastTickMs) < kCountdownIntervalMs) {
    return;
  }
  _lastTickMs = nowMs;
  updateCountdowns();
}
