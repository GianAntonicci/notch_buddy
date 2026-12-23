#pragma once

#include <lvgl.h>
#include <stdint.h>

#include "services/chatgpt_service.h"

class ChatGPTScreen {
 public:
  void create(lv_obj_t* parent);
  void update(const ChatGPTSnapshot& snapshot);
  void tick(uint32_t nowMs);

 private:
  static void onToggleDetails(lv_event_t* event);
  static void animArcValueCb(void* obj, int32_t value);

  void animateArc(lv_obj_t* arc, int32_t targetValue);
  void updateCountdowns();
  void updateDetailsModal();

  lv_obj_t* _planLabel = nullptr;
  lv_obj_t* _statusDot = nullptr;
  lv_obj_t* _statusLabel = nullptr;

  lv_obj_t* _fiveHourArc = nullptr;
  lv_obj_t* _fiveHourPct = nullptr;
  lv_obj_t* _fiveHourReset = nullptr;

  lv_obj_t* _weeklyArc = nullptr;
  lv_obj_t* _weeklyPct = nullptr;
  lv_obj_t* _weeklyReset = nullptr;

  lv_obj_t* _footerToday = nullptr;
  lv_obj_t* _footerWeek = nullptr;
  lv_obj_t* _footerUpdated = nullptr;

  lv_obj_t* _detailsModal = nullptr;
  lv_obj_t* _detailsTodayLine = nullptr;
  lv_obj_t* _detailsWeekLine = nullptr;
  lv_obj_t* _detailsMetaLine = nullptr;

  ChatGPTSnapshot _lastSnapshot;
  uint32_t _lastTickMs = 0;
  bool _detailsVisible = false;
};
