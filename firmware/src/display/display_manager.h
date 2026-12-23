#pragma once

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <lvgl.h>
#include <stdint.h>

class DisplayManager {
 public:
  bool begin();
  void loop();
  void setBrightness(uint8_t brightness);
  void sleepDisplay();
  void wakeDisplay(uint8_t brightness);
  bool isDisplayAsleep() const { return _displayAsleep; }
  bool checkTouchWake();
  void updateBatteryHud(bool visible, uint8_t percent, bool isLow);

  lv_obj_t* addFaceTile(uint8_t colIndex);
  void setActiveFaceTile(lv_obj_t* tile, bool animate = false);
  lv_obj_t* getActiveFaceTile() const;
  bool isFacesRowActive() const;
  void showFacesRow(bool animate = false);
  void showAppsRow(bool animate = false);

  lv_obj_t* addHorizontalTile(uint8_t colIndex);
  void setActiveTile(lv_obj_t* tile, bool animate = false);
  lv_obj_t* getActiveTile() const;
  uint32_t lastTouchMs() const { return _lastTouchMs; }
  lv_display_t* getDisplay() const { return _disp; }

 private:
  static uint32_t lvglTickCb();
  static void lvglFlushCb(lv_display_t* disp,
                          const lv_area_t* area,
                          uint8_t* pxMap);
  static void lvglRounderCb(lv_event_t* event);
  static void lvglTouchCb(lv_indev_t* input, lv_indev_data_t* data);

  Arduino_DataBus* _bus = nullptr;
  Arduino_CO5300* _gfx = nullptr;
  lv_display_t* _disp = nullptr;
  lv_obj_t* _rootTileview = nullptr;
  lv_obj_t* _facesRowTile = nullptr;
  lv_obj_t* _appsRowTile = nullptr;
  lv_obj_t* _facesTileview = nullptr;
  lv_obj_t* _tileview = nullptr;
  lv_obj_t* _batteryHud = nullptr;
  lv_obj_t* _batteryFill = nullptr;
  lv_obj_t* _batteryLabel = nullptr;
  uint8_t* _drawBuf = nullptr;
  uint8_t* _rotBuf = nullptr;
  uint32_t _lastTouchMs = 0;
  bool _displayAsleep = false;
  bool _ignoreTouchUntilRelease = false;
};
