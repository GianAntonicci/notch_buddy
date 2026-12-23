#pragma once

#include <lvgl.h>
#include <stdint.h>
#include <time.h>

class ClockScreen {
 public:
  void create(lv_obj_t* parent);
  void tick(uint32_t nowMs);
  void updateBattery(bool visible, uint8_t percent, bool isLow);

 private:
  void updateDateTime(const struct tm& localTime);

  lv_obj_t* _status = nullptr;
  lv_obj_t* _timeLabel = nullptr;
  lv_obj_t* _weekdayLabel = nullptr;
  lv_obj_t* _dayLabel = nullptr;
  lv_obj_t* _monthLabel = nullptr;
  lv_obj_t* _yearLabel = nullptr;
  lv_obj_t* _batteryBadge = nullptr;
  lv_obj_t* _batteryFill = nullptr;
  lv_obj_t* _batteryLabel = nullptr;
  uint32_t _lastTickMs = 0;
  time_t _lastRenderedEpoch = 0;
  bool _hasValidTime = false;
};
