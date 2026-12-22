#include "display/display_manager.h"

#include <esp_heap_caps.h>
#include <stdlib.h>

#include "config/display_config.h"

bool DisplayManager::begin() {
  _bus = new Arduino_ESP32QSPI(display_config::kPinCs,
                               display_config::kPinSclk,
                               display_config::kPinSdio0,
                               display_config::kPinSdio1,
                               display_config::kPinSdio2,
                               display_config::kPinSdio3);

  _gfx = new Arduino_CO5300(_bus,
                            display_config::kPinReset,
                            display_config::kRotation,
                            display_config::kWidth,
                            display_config::kHeight,
                            display_config::kColOffset1,
                            display_config::kRowOffset1,
                            display_config::kColOffset2,
                            display_config::kRowOffset2);

  if (!_gfx->begin()) {
    return false;
  }

  _gfx->setBrightness(display_config::kDefaultBrightness);
  _gfx->fillScreen(0x0000);

  lv_init();
  lv_tick_set_cb(lvglTickCb);

  _disp = lv_display_create(display_config::kWidth, display_config::kHeight);
  if (_disp == nullptr) {
    return false;
  }

  const size_t drawBufBytes = static_cast<size_t>(display_config::kWidth) *
                              display_config::kLvglBufferLines *
                              sizeof(uint16_t);

  _drawBuf = static_cast<uint8_t*>(
      heap_caps_malloc(drawBufBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  if (_drawBuf == nullptr) {
    _drawBuf = static_cast<uint8_t*>(
        heap_caps_malloc(drawBufBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  }
  if (_drawBuf == nullptr) {
    _drawBuf = static_cast<uint8_t*>(malloc(drawBufBytes));
  }
  if (_drawBuf == nullptr) {
    return false;
  }

  lv_display_set_user_data(_disp, this);
  lv_display_set_rotation(_disp, LV_DISPLAY_ROTATION_0);
  lv_display_set_color_format(_disp, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(_disp, _drawBuf, nullptr, drawBufBytes,
                         LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(_disp, lvglFlushCb);
  lv_display_add_event_cb(_disp, lvglRounderCb, LV_EVENT_INVALIDATE_AREA,
                          nullptr);

  lv_obj_t* screen = lv_screen_active();
  lv_obj_set_style_bg_color(screen, lv_color_hex(0x000000), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_pad_all(screen, 0, LV_PART_MAIN);
  lv_obj_set_style_border_width(screen, 0, LV_PART_MAIN);

  _tileview = lv_tileview_create(screen);
  lv_obj_set_size(_tileview, display_config::kWidth, display_config::kHeight);
  lv_obj_set_style_bg_color(_tileview, lv_color_hex(0x000000), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(_tileview, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_border_width(_tileview, 0, LV_PART_MAIN);
  lv_obj_set_scrollbar_mode(_tileview, LV_SCROLLBAR_MODE_OFF);

  return true;
}

void DisplayManager::loop() {
  lv_timer_handler();
}

void DisplayManager::setBrightness(uint8_t brightness) {
  if (_gfx != nullptr) {
    _gfx->setBrightness(brightness);
  }
}

lv_obj_t* DisplayManager::addHorizontalTile(uint8_t colIndex) {
  if (_tileview == nullptr) {
    return nullptr;
  }

  lv_obj_t* tile = lv_tileview_add_tile(_tileview, colIndex, 0, LV_DIR_HOR);
  lv_obj_set_style_bg_color(tile, lv_color_hex(0x000000), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_pad_all(tile, 0, LV_PART_MAIN);
  lv_obj_set_style_border_width(tile, 0, LV_PART_MAIN);
  lv_obj_set_scrollbar_mode(tile, LV_SCROLLBAR_MODE_OFF);
  return tile;
}

void DisplayManager::setActiveTile(lv_obj_t* tile, bool animate) {
  if (_tileview != nullptr && tile != nullptr) {
    lv_tileview_set_tile(_tileview, tile, animate ? LV_ANIM_ON : LV_ANIM_OFF);
  }
}

uint32_t DisplayManager::lvglTickCb() {
  return millis();
}

void DisplayManager::lvglFlushCb(lv_display_t* disp,
                                 const lv_area_t* area,
                                 uint8_t* pxMap) {
  auto* self = static_cast<DisplayManager*>(lv_display_get_user_data(disp));
  if (self != nullptr && self->_gfx != nullptr) {
    const uint32_t width = static_cast<uint32_t>(lv_area_get_width(area));
    const uint32_t height = static_cast<uint32_t>(lv_area_get_height(area));
    self->_gfx->draw16bitRGBBitmap(area->x1, area->y1,
                                   reinterpret_cast<uint16_t*>(pxMap),
                                   width, height);
  }
  lv_display_flush_ready(disp);
}

void DisplayManager::lvglRounderCb(lv_event_t* event) {
  auto* area = static_cast<lv_area_t*>(lv_event_get_param(event));
  if (area == nullptr) {
    return;
  }

  // O controlador CO5300 exige janelas alinhadas a coordenadas pares.
  area->x1 &= ~1;
  area->y1 &= ~1;
  area->x2 |= 1;
  area->y2 |= 1;
}
