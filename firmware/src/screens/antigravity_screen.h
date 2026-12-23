#pragma once

#include <lvgl.h>
#include <stdint.h>

#include "services/antigravity_service.h"

class AntigravityScreen {
 public:
  void create(lv_obj_t* parent);
  void update(const AntigravitySnapshot& snapshot);
  void tick(uint32_t nowMs);

 private:
  static void onPrevGroup(lv_event_t* event);
  static void onNextGroup(lv_event_t* event);
  static void onToggleDetails(lv_event_t* event);
  static void animArcValueCb(void* obj, int32_t value);

  void animateArc(lv_obj_t* arc, int32_t targetValue);
  void renderSelectedGroup();
  void updateCountdowns();
  void updateDetailsModal();

  lv_obj_t* _planLabel = nullptr;
  lv_obj_t* _statusDot = nullptr;
  lv_obj_t* _statusLabel = nullptr;

  lv_obj_t* _groupLabel = nullptr;
  lv_obj_t* _prevBtn = nullptr;
  lv_obj_t* _nextBtn = nullptr;

  lv_obj_t* _leftTitle = nullptr;
  lv_obj_t* _leftArc = nullptr;
  lv_obj_t* _leftPct = nullptr;
  lv_obj_t* _leftReset = nullptr;

  lv_obj_t* _rightTitle = nullptr;
  lv_obj_t* _rightArc = nullptr;
  lv_obj_t* _rightPct = nullptr;
  lv_obj_t* _rightReset = nullptr;

  lv_obj_t* _footerToday = nullptr;
  lv_obj_t* _footerWeek = nullptr;
  lv_obj_t* _footerUpdated = nullptr;

  lv_obj_t* _detailsModal = nullptr;
  lv_obj_t* _detailsModelsLine = nullptr;
  lv_obj_t* _detailsExtraLimitsLine = nullptr;
  lv_obj_t* _detailsTokensLine = nullptr;
  lv_obj_t* _detailsScopeLine = nullptr;

  AntigravitySnapshot _lastSnapshot;
  uint8_t _selectedGroup = 0;
  uint32_t _lastTickMs = 0;
  bool _detailsVisible = false;
};
