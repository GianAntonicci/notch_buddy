#pragma once

#include <lvgl.h>
#include <stdint.h>

class DisplayManager;

enum class ExpressionType : uint8_t {
  Neutral = 0,
  Happy,
  Angry,
  Scared,
  Sad,
  Surprised,
  Thinking,
  Sleepy,
  Count,
};

const char* expressionToString(ExpressionType expr);

class FaceScreen {
 public:
  bool create(DisplayManager& display);
  void setExpression(ExpressionType expr, bool animate = true);
  ExpressionType selectDifferentExpression(bool animate = false);
  ExpressionType getExpression() const;
  void tick(uint32_t nowMs);

 private:
  static constexpr uint8_t kFaceCount =
      static_cast<uint8_t>(ExpressionType::Count);

  struct FaceNodes {
    lv_obj_t* tile = nullptr;
    lv_obj_t* leftEye = nullptr;
    lv_obj_t* rightEye = nullptr;
    lv_obj_t* leftDetail = nullptr;
    lv_obj_t* rightDetail = nullptr;
    lv_obj_t* leftMask = nullptr;
    lv_obj_t* rightMask = nullptr;
    lv_obj_t* leftBrow = nullptr;
    lv_obj_t* rightBrow = nullptr;
    lv_obj_t* extra1 = nullptr;
    lv_obj_t* extra2 = nullptr;
    lv_obj_t* extra3 = nullptr;
  };

  void buildNeutral(FaceNodes& n);
  void buildHappy(FaceNodes& n);
  void buildAngry(FaceNodes& n);
  void buildScared(FaceNodes& n);
  void buildSad(FaceNodes& n);
  void buildSurprised(FaceNodes& n);
  void buildThinking(FaceNodes& n);
  void buildSleepy(FaceNodes& n);

  void animateNeutral(FaceNodes& n, uint32_t nowMs);
  void animateHappy(FaceNodes& n, uint32_t nowMs);
  void animateAngry(FaceNodes& n, uint32_t nowMs);
  void animateScared(FaceNodes& n, uint32_t nowMs);
  void animateSad(FaceNodes& n, uint32_t nowMs);
  void animateSurprised(FaceNodes& n, uint32_t nowMs);
  void animateThinking(FaceNodes& n, uint32_t nowMs);
  void animateSleepy(FaceNodes& n, uint32_t nowMs);

  DisplayManager* _display = nullptr;
  FaceNodes _faces[kFaceCount];
  uint32_t _lastTickMs = 0;
};
