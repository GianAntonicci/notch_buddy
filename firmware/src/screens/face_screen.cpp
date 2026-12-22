#include "screens/face_screen.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_system.h>
#include <math.h>

#include "display/display_manager.h"

namespace {

constexpr uint32_t kAnimIntervalMs = 30;
constexpr int32_t kLeftEyeX = 152;
constexpr int32_t kRightEyeX = 304;
constexpr float kTwoPi = 6.2831853f;

lv_obj_t* makeShape(lv_obj_t* parent, int32_t cx, int32_t cy, int32_t w,
                    int32_t h, int32_t radius, uint32_t color,
                    lv_opa_t opa = LV_OPA_COVER) {
  lv_obj_t* obj = lv_obj_create(parent);
  lv_obj_remove_style_all(obj);
  lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_size(obj, w, h);
  lv_obj_set_pos(obj, cx - w / 2, cy - h / 2);
  lv_obj_set_style_bg_color(obj, lv_color_hex(color), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(obj, opa, LV_PART_MAIN);
  lv_obj_set_style_radius(obj, radius, LV_PART_MAIN);
  return obj;
}

void setCenteredPos(lv_obj_t* obj, int32_t cx, int32_t cy, int32_t w,
                    int32_t h) {
  lv_obj_set_size(obj, w, h);
  lv_obj_set_pos(obj, cx - w / 2, cy - h / 2);
}

void setRotation(lv_obj_t* obj, int32_t w, int32_t h, int32_t angleTenthsDeg) {
  lv_obj_set_style_transform_pivot_x(obj, w / 2, LV_PART_MAIN);
  lv_obj_set_style_transform_pivot_y(obj, h / 2, LV_PART_MAIN);
  lv_obj_set_style_transform_rotation(obj, angleTenthsDeg, LV_PART_MAIN);
}

lv_obj_t* makeZLabel(lv_obj_t* parent, const char* text, const lv_font_t* font,
                     uint32_t color, int32_t x, int32_t y) {
  lv_obj_t* label = lv_label_create(parent);
  lv_label_set_text(label, text);
  lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_text_font(label, font, LV_PART_MAIN);
  lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN);
  lv_obj_set_pos(label, x, y);
  return label;
}

// Returns blink openness in [0.08, 1.0]: 1.0 = open, 0.08 = closed.
float computeBlinkFactor(uint32_t nowMs, uint32_t periodMs,
                         uint32_t blinkDurationMs) {
  const uint32_t phase = nowMs % periodMs;
  if (phase >= blinkDurationMs) {
    return 1.0f;
  }
  const float half = static_cast<float>(blinkDurationMs) * 0.5f;
  const float dist = fabsf(static_cast<float>(phase) - half) / half;
  return 0.08f + 0.92f * dist;
}

}  // namespace

const char* expressionToString(ExpressionType expr) {
  switch (expr) {
    case ExpressionType::Neutral:
      return "Neutro";
    case ExpressionType::Happy:
      return "Feliz";
    case ExpressionType::Angry:
      return "Raiva";
    case ExpressionType::Scared:
      return "Medo";
    case ExpressionType::Sad:
      return "Triste";
    case ExpressionType::Surprised:
      return "Surpreso";
    case ExpressionType::Thinking:
      return "Pensando";
    case ExpressionType::Sleepy:
      return "Sono";
    case ExpressionType::Count:
      break;
  }
  return "Neutro";
}

bool FaceScreen::create(DisplayManager& display) {
  _display = &display;

  for (uint8_t i = 0; i < kFaceCount; ++i) {
    _faces[i].tile = _display->addFaceTile(i);
    if (_faces[i].tile == nullptr) {
      return false;
    }
  }

  buildNeutral(_faces[static_cast<uint8_t>(ExpressionType::Neutral)]);
  buildHappy(_faces[static_cast<uint8_t>(ExpressionType::Happy)]);
  buildAngry(_faces[static_cast<uint8_t>(ExpressionType::Angry)]);
  buildScared(_faces[static_cast<uint8_t>(ExpressionType::Scared)]);
  buildSad(_faces[static_cast<uint8_t>(ExpressionType::Sad)]);
  buildSurprised(_faces[static_cast<uint8_t>(ExpressionType::Surprised)]);
  buildThinking(_faces[static_cast<uint8_t>(ExpressionType::Thinking)]);
  buildSleepy(_faces[static_cast<uint8_t>(ExpressionType::Sleepy)]);

  selectDifferentExpression(false);
  return true;
}

ExpressionType FaceScreen::selectDifferentExpression(bool animate) {
  Preferences prefs;
  const bool prefsOpen = prefs.begin("buddy", false);
  uint8_t prevIdx = prefsOpen ? prefs.getUChar("last_expr", kFaceCount)
                              : static_cast<uint8_t>(getExpression());

  uint8_t nextIdx = static_cast<uint8_t>(esp_random() % kFaceCount);
  if (kFaceCount > 1 && nextIdx == prevIdx) {
    const uint8_t offset =
        1 + static_cast<uint8_t>(esp_random() % (kFaceCount - 1));
    nextIdx = static_cast<uint8_t>((prevIdx + offset) % kFaceCount);
  }

  if (prefsOpen) {
    prefs.putUChar("last_expr", nextIdx);
    prefs.end();
  }

  const auto nextExpr = static_cast<ExpressionType>(nextIdx);
  setExpression(nextExpr, animate);
  Serial.printf("[Face] Expressao selecionada: %s\n",
                expressionToString(nextExpr));
  return nextExpr;
}

void FaceScreen::setExpression(ExpressionType expr, bool animate) {
  if (_display == nullptr) {
    return;
  }
  const uint8_t idx = static_cast<uint8_t>(expr);
  if (idx >= kFaceCount || _faces[idx].tile == nullptr) {
    return;
  }
  _display->setActiveFaceTile(_faces[idx].tile, animate);
}

ExpressionType FaceScreen::getExpression() const {
  if (_display == nullptr) {
    return ExpressionType::Neutral;
  }
  lv_obj_t* active = _display->getActiveFaceTile();
  for (uint8_t i = 0; i < kFaceCount; ++i) {
    if (_faces[i].tile == active) {
      return static_cast<ExpressionType>(i);
    }
  }
  return ExpressionType::Neutral;
}

void FaceScreen::tick(uint32_t nowMs) {
  if (_display == nullptr || !_display->isFacesRowActive()) {
    return;
  }
  if (_lastTickMs != 0 && (nowMs - _lastTickMs) < kAnimIntervalMs) {
    return;
  }
  _lastTickMs = nowMs;

  const ExpressionType current = getExpression();
  FaceNodes& n = _faces[static_cast<uint8_t>(current)];
  if (n.tile == nullptr) {
    return;
  }

  switch (current) {
    case ExpressionType::Neutral:
      animateNeutral(n, nowMs);
      break;
    case ExpressionType::Happy:
      animateHappy(n, nowMs);
      break;
    case ExpressionType::Angry:
      animateAngry(n, nowMs);
      break;
    case ExpressionType::Scared:
      animateScared(n, nowMs);
      break;
    case ExpressionType::Sad:
      animateSad(n, nowMs);
      break;
    case ExpressionType::Surprised:
      animateSurprised(n, nowMs);
      break;
    case ExpressionType::Thinking:
      animateThinking(n, nowMs);
      break;
    case ExpressionType::Sleepy:
      animateSleepy(n, nowMs);
      break;
    case ExpressionType::Count:
      break;
  }
}

void FaceScreen::buildNeutral(FaceNodes& n) {
  n.leftEye = makeShape(n.tile, kLeftEyeX, 140, 84, 102, 30, 0x5CE1FF);
  n.rightEye = makeShape(n.tile, kRightEyeX, 140, 84, 102, 30, 0x5CE1FF);
  n.leftDetail =
      makeShape(n.tile, kLeftEyeX + 20, 118, 14, 14, 7, 0xFFFFFF, 220);
  n.rightDetail =
      makeShape(n.tile, kRightEyeX + 20, 118, 14, 14, 7, 0xFFFFFF, 220);
}

void FaceScreen::buildHappy(FaceNodes& n) {
  n.leftEye = makeShape(n.tile, kLeftEyeX, 134, 92, 92, 46, 0x4DFFBE);
  n.rightEye = makeShape(n.tile, kRightEyeX, 134, 92, 92, 46, 0x4DFFBE);
  // Black lower cheek circles carve crisp upward smiling arcs.
  n.leftMask = makeShape(n.tile, kLeftEyeX, 176, 106, 98, 50, 0x000000);
  n.rightMask = makeShape(n.tile, kRightEyeX, 176, 106, 98, 50, 0x000000);
  // Soft pink blush ovals below outer corners.
  n.leftDetail = makeShape(n.tile, 110, 176, 46, 20, 10, 0xFF6B9D, 175);
  n.rightDetail = makeShape(n.tile, 346, 176, 46, 20, 10, 0xFF6B9D, 175);
}

void FaceScreen::buildAngry(FaceNodes& n) {
  n.leftEye = makeShape(n.tile, kLeftEyeX, 150, 90, 86, 26, 0xFF3B30);
  n.rightEye = makeShape(n.tile, kRightEyeX, 150, 90, 86, 26, 0xFF3B30);
  n.leftMask = makeShape(n.tile, kLeftEyeX + 6, 108, 116, 42, 4, 0x000000);
  n.rightMask = makeShape(n.tile, kRightEyeX - 6, 108, 116, 42, 4, 0x000000);
  setRotation(n.leftMask, 116, 42, 180);
  setRotation(n.rightMask, 116, 42, -180);

  n.leftBrow = makeShape(n.tile, kLeftEyeX + 4, 92, 96, 15, 7, 0xFF8A65);
  n.rightBrow = makeShape(n.tile, kRightEyeX - 4, 92, 96, 15, 7, 0xFF8A65);
  setRotation(n.leftBrow, 96, 15, 180);
  setRotation(n.rightBrow, 96, 15, -180);
}

void FaceScreen::buildScared(FaceNodes& n) {
  n.leftEye = makeShape(n.tile, kLeftEyeX, 148, 84, 104, 38, 0xA8E6FF);
  n.rightEye = makeShape(n.tile, kRightEyeX, 148, 84, 104, 38, 0xA8E6FF);
  n.leftDetail = makeShape(n.tile, kLeftEyeX, 148, 26, 26, 13, 0x000000);
  n.rightDetail = makeShape(n.tile, kRightEyeX, 148, 26, 26, 13, 0x000000);

  n.leftBrow = makeShape(n.tile, kLeftEyeX - 6, 76, 80, 12, 6, 0xA8E6FF);
  n.rightBrow = makeShape(n.tile, kRightEyeX + 6, 76, 80, 12, 6, 0xA8E6FF);
  setRotation(n.leftBrow, 80, 12, -200);
  setRotation(n.rightBrow, 80, 12, 200);

  // Sweat drop on right temple (rounded drop + specular highlight).
  n.extra1 = makeShape(n.tile, 374, 88, 20, 28, 10, 0x4FC3F7);
  n.extra2 = makeShape(n.tile, 371, 86, 6, 8, 3, 0xFFFFFF, 200);
}

void FaceScreen::buildSad(FaceNodes& n) {
  n.leftEye = makeShape(n.tile, kLeftEyeX, 152, 86, 88, 32, 0x5C9DFF);
  n.rightEye = makeShape(n.tile, kRightEyeX, 152, 86, 88, 32, 0x5C9DFF);
  n.leftMask = makeShape(n.tile, kLeftEyeX - 6, 110, 114, 40, 4, 0x000000);
  n.rightMask = makeShape(n.tile, kRightEyeX + 6, 110, 114, 40, 4, 0x000000);
  setRotation(n.leftMask, 114, 40, -160);
  setRotation(n.rightMask, 114, 40, 160);

  n.leftBrow = makeShape(n.tile, kLeftEyeX - 4, 94, 86, 12, 6, 0x8ABEFF);
  n.rightBrow = makeShape(n.tile, kRightEyeX + 4, 94, 86, 12, 6, 0x8ABEFF);
  setRotation(n.leftBrow, 86, 12, -160);
  setRotation(n.rightBrow, 86, 12, 160);

  // Glistening tear drop under right eye.
  n.extra1 = makeShape(n.tile, 336, 202, 16, 24, 8, 0x7CE0FF);
}

void FaceScreen::buildSurprised(FaceNodes& n) {
  n.leftEye = makeShape(n.tile, kLeftEyeX, 152, 96, 110, 48, 0xFFE45E);
  n.rightEye = makeShape(n.tile, kRightEyeX, 152, 96, 110, 48, 0xFFE45E);
  n.leftDetail =
      makeShape(n.tile, kLeftEyeX + 20, 128, 18, 18, 9, 0xFFFFFF, 240);
  n.rightDetail =
      makeShape(n.tile, kRightEyeX + 20, 128, 18, 18, 9, 0xFFFFFF, 240);

  n.leftBrow = makeShape(n.tile, kLeftEyeX, 70, 74, 12, 6, 0xFFEE96);
  n.rightBrow = makeShape(n.tile, kRightEyeX, 70, 74, 12, 6, 0xFFEE96);
  setRotation(n.leftBrow, 74, 12, -80);
  setRotation(n.rightBrow, 74, 12, 80);
}

void FaceScreen::buildThinking(FaceNodes& n) {
  n.leftEye = makeShape(n.tile, kLeftEyeX + 2, 148, 84, 74, 26, 0xA78BFA);
  n.rightEye = makeShape(n.tile, kRightEyeX + 2, 138, 84, 96, 30, 0xA78BFA);
  n.leftBrow = makeShape(n.tile, kLeftEyeX + 2, 94, 82, 12, 6, 0xC4B5FD);
  n.rightBrow = makeShape(n.tile, kRightEyeX + 2, 70, 82, 12, 6, 0xC4B5FD);
  setRotation(n.leftBrow, 82, 12, 40);
  setRotation(n.rightBrow, 82, 12, -100);

  // Three floating thought dots in top-right.
  n.extra1 = makeShape(n.tile, 376, 86, 12, 12, 6, 0xC4B5FD, 230);
  n.extra2 = makeShape(n.tile, 394, 70, 16, 16, 8, 0xC4B5FD, 230);
  n.extra3 = makeShape(n.tile, 414, 52, 20, 20, 10, 0xC4B5FD, 230);
}

void FaceScreen::buildSleepy(FaceNodes& n) {
  n.leftEye = makeShape(n.tile, kLeftEyeX, 158, 88, 34, 17, 0x7A89C2);
  n.rightEye = makeShape(n.tile, kRightEyeX, 158, 88, 34, 17, 0x7A89C2);
  n.extra1 = makeZLabel(n.tile, "z", &lv_font_montserrat_16, 0x8C9CD6, 344, 98);
  n.extra2 = makeZLabel(n.tile, "Z", &lv_font_montserrat_22, 0xA6B4E8, 368, 66);
  n.extra3 = makeZLabel(n.tile, "Z", &lv_font_montserrat_22, 0xC6D2FF, 396, 36);
}

void FaceScreen::animateNeutral(FaceNodes& n, uint32_t nowMs) {
  const float t = static_cast<float>(nowMs) * 0.001f;
  const float glanceRaw = sinf(t * 0.85f);
  const int32_t dx = static_cast<int32_t>(lroundf(glanceRaw * 12.0f));
  const int32_t dy = static_cast<int32_t>(lroundf(sinf(t * 1.7f) * 3.0f));

  const float open = computeBlinkFactor(nowMs, 3400, 160);
  const int32_t eyeH = static_cast<int32_t>(lroundf(102.0f * open));

  setCenteredPos(n.leftEye, kLeftEyeX + dx, 140 + dy, 84, eyeH);
  setCenteredPos(n.rightEye, kRightEyeX + dx, 140 + dy, 84, eyeH);

  const lv_opa_t dotOpa = (open > 0.6f) ? 220 : 0;
  lv_obj_set_style_bg_opa(n.leftDetail, dotOpa, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(n.rightDetail, dotOpa, LV_PART_MAIN);
  setCenteredPos(n.leftDetail, kLeftEyeX + dx + 20, 118 + dy, 14, 14);
  setCenteredPos(n.rightDetail, kRightEyeX + dx + 20, 118 + dy, 14, 14);
}

void FaceScreen::animateHappy(FaceNodes& n, uint32_t nowMs) {
  const float t = static_cast<float>(nowMs) * 0.001f;
  const int32_t bounce = static_cast<int32_t>(lroundf(sinf(t * 4.2f) * 7.0f));
  const int32_t squint =
      static_cast<int32_t>(lroundf(sinf(t * 4.2f + 0.6f) * 4.0f));

  setCenteredPos(n.leftEye, kLeftEyeX, 134 + bounce, 92, 92);
  setCenteredPos(n.rightEye, kRightEyeX, 134 + bounce, 92, 92);
  setCenteredPos(n.leftMask, kLeftEyeX, 176 + bounce + squint, 106, 98);
  setCenteredPos(n.rightMask, kRightEyeX, 176 + bounce + squint, 106, 98);

  const lv_opa_t blushOpa =
      static_cast<lv_opa_t>(155 + static_cast<int>(sinf(t * 4.2f) * 40.0f));
  lv_obj_set_style_bg_opa(n.leftDetail, blushOpa, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(n.rightDetail, blushOpa, LV_PART_MAIN);
  setCenteredPos(n.leftDetail, 110, 176 + bounce / 2, 46, 20);
  setCenteredPos(n.rightDetail, 346, 176 + bounce / 2, 46, 20);
}

void FaceScreen::animateAngry(FaceNodes& n, uint32_t nowMs) {
  const float t = static_cast<float>(nowMs) * 0.001f;
  const int32_t sx = static_cast<int32_t>(lroundf(sinf(t * 28.0f) * 3.0f));
  const int32_t sy = static_cast<int32_t>(lroundf(cosf(t * 33.0f) * 2.0f));
  const int32_t furrow =
      static_cast<int32_t>(lroundf((sinf(t * 3.5f) + 1.0f) * 2.5f));
  const int32_t angle = 180 + furrow * 8;

  setCenteredPos(n.leftEye, kLeftEyeX + sx, 150 + sy, 90, 86);
  setCenteredPos(n.rightEye, kRightEyeX + sx, 150 + sy, 90, 86);
  setCenteredPos(n.leftMask, kLeftEyeX + 6 + sx, 108 + sy + furrow, 116, 42);
  setCenteredPos(n.rightMask, kRightEyeX - 6 + sx, 108 + sy + furrow, 116, 42);
  setRotation(n.leftMask, 116, 42, angle);
  setRotation(n.rightMask, 116, 42, -angle);

  setCenteredPos(n.leftBrow, kLeftEyeX + 4 + sx, 92 + sy + furrow, 96, 15);
  setCenteredPos(n.rightBrow, kRightEyeX - 4 + sx, 92 + sy + furrow, 96, 15);
  setRotation(n.leftBrow, 96, 15, angle);
  setRotation(n.rightBrow, 96, 15, -angle);
}

void FaceScreen::animateScared(FaceNodes& n, uint32_t nowMs) {
  const float t = static_cast<float>(nowMs) * 0.001f;
  const int32_t ex = static_cast<int32_t>(lroundf(sinf(t * 24.0f) * 2.0f));
  const int32_t px = static_cast<int32_t>(lroundf(sinf(t * 38.0f) * 5.0f));
  const int32_t py = static_cast<int32_t>(lroundf(cosf(t * 43.0f) * 4.0f));
  const int32_t browY = static_cast<int32_t>(lroundf(sinf(t * 9.0f) * 3.0f));

  setCenteredPos(n.leftEye, kLeftEyeX + ex, 148, 84, 104);
  setCenteredPos(n.rightEye, kRightEyeX + ex, 148, 84, 104);
  setCenteredPos(n.leftDetail, kLeftEyeX + px, 148 + py, 26, 26);
  setCenteredPos(n.rightDetail, kRightEyeX + px, 148 + py, 26, 26);
  setCenteredPos(n.leftBrow, kLeftEyeX - 6, 76 + browY, 80, 12);
  setCenteredPos(n.rightBrow, kRightEyeX + 6, 76 + browY, 80, 12);

  // Sweat drop slides down smoothly and resets.
  const float dropCycle = static_cast<float>(nowMs % 1800) / 1800.0f;
  const int32_t dropY = 76 + static_cast<int32_t>(lroundf(dropCycle * 44.0f));
  const lv_opa_t dropOpa =
      static_cast<lv_opa_t>(255.0f * (1.0f - dropCycle * dropCycle));
  setCenteredPos(n.extra1, 374, dropY, 20, 28);
  setCenteredPos(n.extra2, 371, dropY - 2, 6, 8);
  lv_obj_set_style_bg_opa(n.extra1, dropOpa, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(n.extra2, (dropOpa * 3) / 4, LV_PART_MAIN);
}

void FaceScreen::animateSad(FaceNodes& n, uint32_t nowMs) {
  const float t = static_cast<float>(nowMs) * 0.001f;
  const int32_t sigh = static_cast<int32_t>(lroundf(sinf(t * 1.4f) * 5.0f));

  setCenteredPos(n.leftEye, kLeftEyeX, 152 + sigh, 86, 88);
  setCenteredPos(n.rightEye, kRightEyeX, 152 + sigh, 86, 88);
  setCenteredPos(n.leftMask, kLeftEyeX - 6, 110 + sigh, 114, 40);
  setCenteredPos(n.rightMask, kRightEyeX + 6, 110 + sigh, 114, 40);
  setCenteredPos(n.leftBrow, kLeftEyeX - 4, 94 + sigh, 86, 12);
  setCenteredPos(n.rightBrow, kRightEyeX + 4, 94 + sigh, 86, 12);

  // Tear drop forms, falls, and fades cleanly.
  const float tearCycle = static_cast<float>(nowMs % 2400) / 2400.0f;
  const int32_t tearY =
      192 + sigh + static_cast<int32_t>(lroundf(tearCycle * 46.0f));
  const lv_opa_t tearOpa =
      (tearCycle < 0.2f)
          ? static_cast<lv_opa_t>(tearCycle / 0.2f * 255.0f)
          : static_cast<lv_opa_t>((1.0f - (tearCycle - 0.2f) / 0.8f) * 255.0f);
  setCenteredPos(n.extra1, 336, tearY, 16, 24);
  lv_obj_set_style_bg_opa(n.extra1, tearOpa, LV_PART_MAIN);
}

void FaceScreen::animateSurprised(FaceNodes& n, uint32_t nowMs) {
  const float t = static_cast<float>(nowMs) * 0.001f;
  const float pulse = sinf(t * 3.6f);
  const float open = computeBlinkFactor(nowMs, 4200, 140);
  const int32_t w = 96 + static_cast<int32_t>(lroundf(pulse * 4.0f));
  const int32_t h =
      static_cast<int32_t>(lroundf((110.0f + pulse * 5.0f) * open));
  const int32_t browY = 70 - static_cast<int32_t>(lroundf(pulse * 5.0f));

  setCenteredPos(n.leftEye, kLeftEyeX, 152, w, h);
  setCenteredPos(n.rightEye, kRightEyeX, 152, w, h);
  setCenteredPos(n.leftBrow, kLeftEyeX, browY, 74, 12);
  setCenteredPos(n.rightBrow, kRightEyeX, browY, 74, 12);

  const lv_opa_t dotOpa = (open > 0.6f) ? 240 : 0;
  lv_obj_set_style_bg_opa(n.leftDetail, dotOpa, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(n.rightDetail, dotOpa, LV_PART_MAIN);
}

void FaceScreen::animateThinking(FaceNodes& n, uint32_t nowMs) {
  const float t = static_cast<float>(nowMs) * 0.001f;
  const int32_t gx = static_cast<int32_t>(lroundf(sinf(t * 1.1f) * 12.0f));
  const int32_t browBob = static_cast<int32_t>(lroundf(sinf(t * 2.2f) * 4.0f));

  setCenteredPos(n.leftEye, kLeftEyeX + gx, 148, 84, 74);
  setCenteredPos(n.rightEye, kRightEyeX + gx, 138, 84, 96);
  setCenteredPos(n.leftBrow, kLeftEyeX + gx / 2, 94, 82, 12);
  setCenteredPos(n.rightBrow, kRightEyeX + gx / 2, 70 + browBob, 82, 12);

  // Sequential pulsing thought dots.
  lv_obj_t* dots[3] = {n.extra1, n.extra2, n.extra3};
  for (int i = 0; i < 3; ++i) {
    const float wave = (sinf(t * 3.8f - static_cast<float>(i) * 1.1f) + 1.0f) *
                       0.5f;
    const lv_opa_t opa = static_cast<lv_opa_t>(65.0f + wave * 190.0f);
    lv_obj_set_style_bg_opa(dots[i], opa, LV_PART_MAIN);
  }
}

void FaceScreen::animateSleepy(FaceNodes& n, uint32_t nowMs) {
  const float t = static_cast<float>(nowMs) * 0.001f;
  const float breath = (sinf(t * 1.7f) + 1.0f) * 0.5f;
  const int32_t eyeH = 14 + static_cast<int32_t>(lroundf(breath * 20.0f));

  setCenteredPos(n.leftEye, kLeftEyeX, 158, 88, eyeH);
  setCenteredPos(n.rightEye, kRightEyeX, 158, 88, eyeH);

  // Gently drifting Zzz with staggered phases.
  lv_obj_t* zs[3] = {n.extra1, n.extra2, n.extra3};
  constexpr int32_t kBaseX[3] = {344, 368, 396};
  constexpr int32_t kBaseY[3] = {104, 72, 42};
  for (int i = 0; i < 3; ++i) {
    const float phase =
        fmodf(t * 0.45f + static_cast<float>(i) * 0.33f, 1.0f);
    const int32_t dy = -static_cast<int32_t>(lroundf(phase * 18.0f));
    const int32_t dx =
        static_cast<int32_t>(lroundf(sinf(phase * kTwoPi) * 5.0f));
    const float fade = (phase < 0.25f) ? (phase / 0.25f)
                                       : (1.0f - (phase - 0.25f) / 0.75f);
    lv_obj_set_pos(zs[i], kBaseX[i] + dx, kBaseY[i] + dy);
    lv_obj_set_style_text_opa(
        zs[i], static_cast<lv_opa_t>(fade * 255.0f), LV_PART_MAIN);
  }
}
