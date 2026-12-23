#include "display/display_manager.h"

#include <Wire.h>
#include <esp_heap_caps.h>
#include <stdlib.h>

#include "config/display_config.h"

namespace {

uint8_t* allocateDisplayBuffer(size_t bytes) {
  uint8_t* buf = static_cast<uint8_t*>(
      heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  if (buf == nullptr) {
    buf = static_cast<uint8_t*>(
        heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  }
  if (buf == nullptr) {
    buf = static_cast<uint8_t*>(malloc(bytes));
  }
  return buf;
}

}  // namespace

bool DisplayManager::begin() {
  _bus = new Arduino_ESP32QSPI(display_config::kPinCs,
                               display_config::kPinSclk,
                               display_config::kPinSdio0,
                               display_config::kPinSdio1,
                               display_config::kPinSdio2,
                               display_config::kPinSdio3);

  _gfx = new Arduino_CO5300(_bus,
                            display_config::kPinReset,
                            display_config::kHardwareRotation,
                            display_config::kPhysicalWidth,
                            display_config::kPhysicalHeight,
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

  // Cria o display com a resolucao fisica do painel e rotaciona via LVGL para paisagem (456x280).
  _disp = lv_display_create(display_config::kPhysicalWidth,
                            display_config::kPhysicalHeight);
  if (_disp == nullptr) {
    return false;
  }

  const size_t drawBufBytes = static_cast<size_t>(display_config::kWidth) *
                              display_config::kLvglBufferLines *
                              sizeof(uint16_t);

  _drawBuf = allocateDisplayBuffer(drawBufBytes);
  _rotBuf = allocateDisplayBuffer(drawBufBytes);
  if (_drawBuf == nullptr || _rotBuf == nullptr) {
    return false;
  }

  lv_display_set_user_data(_disp, this);
  lv_display_set_color_format(_disp, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(_disp, _drawBuf, nullptr, drawBufBytes,
                         LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_rotation(_disp, display_config::kLvglRotation);
  lv_display_set_flush_cb(_disp, lvglFlushCb);
  lv_display_add_event_cb(_disp, lvglRounderCb, LV_EVENT_INVALIDATE_AREA,
                          nullptr);

  lv_obj_t* screen = lv_screen_active();
  lv_obj_set_style_bg_color(screen, lv_color_hex(0x000000), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_pad_all(screen, 0, LV_PART_MAIN);
  lv_obj_set_style_border_width(screen, 0, LV_PART_MAIN);

  auto styleBlackContainer = [](lv_obj_t* obj) {
    lv_obj_set_style_bg_color(obj, lv_color_hex(0x000000), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(obj, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(obj, 0, LV_PART_MAIN);
    lv_obj_set_scrollbar_mode(obj, LV_SCROLLBAR_MODE_OFF);
  };

  _rootTileview = lv_tileview_create(screen);
  lv_obj_set_size(_rootTileview, display_config::kWidth, display_config::kHeight);
  styleBlackContainer(_rootTileview);
  lv_obj_set_scroll_dir(_rootTileview, LV_DIR_VER);

  _facesRowTile = lv_tileview_add_tile(_rootTileview, 0, 0, LV_DIR_BOTTOM);
  styleBlackContainer(_facesRowTile);

  _appsRowTile = lv_tileview_add_tile(_rootTileview, 0, 1, LV_DIR_TOP);
  styleBlackContainer(_appsRowTile);

  _facesTileview = lv_tileview_create(_facesRowTile);
  lv_obj_set_size(_facesTileview, display_config::kWidth, display_config::kHeight);
  styleBlackContainer(_facesTileview);
  lv_obj_set_scroll_dir(_facesTileview, LV_DIR_HOR);
  lv_obj_add_flag(_facesTileview, LV_OBJ_FLAG_SCROLL_CHAIN_VER);

  _tileview = lv_tileview_create(_appsRowTile);
  lv_obj_set_size(_tileview, display_config::kWidth, display_config::kHeight);
  styleBlackContainer(_tileview);
  lv_obj_set_scroll_dir(_tileview, LV_DIR_HOR);
  lv_obj_add_flag(_tileview, LV_OBJ_FLAG_SCROLL_CHAIN_VER);

  lv_tileview_set_tile(_rootTileview, _facesRowTile, LV_ANIM_OFF);

  if (display_config::kPinTouchInt >= 0) {
    pinMode(display_config::kPinTouchInt, INPUT_PULLUP);
  }
  _lastTouchMs = millis();

  if (Wire.begin(display_config::kPinTouchSda, display_config::kPinTouchScl,
                 400000)) {
    Wire.setTimeOut(5);
    if (lv_indev_t* touch = lv_indev_create()) {
      lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
      lv_indev_set_display(touch, _disp);
      lv_indev_set_user_data(touch, this);
      lv_indev_set_read_cb(touch, lvglTouchCb);
    }
  }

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

void DisplayManager::sleepDisplay() {
  if (_gfx == nullptr || _displayAsleep) {
    return;
  }
  _displayAsleep = true;
  _gfx->setBrightness(0);
  _gfx->displayOff();
}

void DisplayManager::wakeDisplay(uint8_t brightness) {
  if (_gfx == nullptr || !_displayAsleep) {
    return;
  }
  _gfx->displayOn();
  _gfx->setBrightness(brightness);
  _displayAsleep = false;
  _ignoreTouchUntilRelease = true;
  _lastTouchMs = millis();
  lv_obj_invalidate(lv_screen_active());
}

bool DisplayManager::checkTouchWake() {
  if (!_displayAsleep) {
    return false;
  }
  if (display_config::kPinTouchInt >= 0 &&
      digitalRead(display_config::kPinTouchInt) == LOW) {
    _lastTouchMs = millis();
    return true;
  }

  constexpr uint8_t kFirstTouchRegister = 0x02;
  Wire.beginTransmission(display_config::kTouchAddress);
  Wire.write(kFirstTouchRegister);
  if (Wire.endTransmission(false) != 0 ||
      Wire.requestFrom(display_config::kTouchAddress,
                       static_cast<uint8_t>(1)) != 1) {
    return false;
  }
  const int points = Wire.read() & 0x0F;
  if (points >= 1) {
    _lastTouchMs = millis();
    return true;
  }
  return false;
}

void DisplayManager::updateBatteryHud(bool visible,
                                      uint8_t percent,
                                      bool isLow) {
  if (_disp == nullptr) {
    return;
  }

  if (_batteryHud == nullptr) {
    if (!visible) {
      return;
    }
    lv_obj_t* topLayer = lv_layer_top();
    _batteryHud = lv_obj_create(topLayer);
    lv_obj_set_size(_batteryHud, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(_batteryHud, LV_ALIGN_TOP_RIGHT, -10, 6);
    lv_obj_set_style_bg_color(_batteryHud, lv_color_hex(0x000000), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(_batteryHud, LV_OPA_70, LV_PART_MAIN);
    lv_obj_set_style_border_width(_batteryHud, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(_batteryHud, 8, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(_batteryHud, 6, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(_batteryHud, 3, LV_PART_MAIN);
    lv_obj_set_flex_flow(_batteryHud, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(_batteryHud, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(_batteryHud, 5, LV_PART_MAIN);
    lv_obj_remove_flag(_batteryHud, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(_batteryHud, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* outline = lv_obj_create(_batteryHud);
    lv_obj_set_size(outline, 20, 10);
    lv_obj_set_style_bg_opa(outline, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_color(outline, lv_color_hex(0x9E9E9E), LV_PART_MAIN);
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

    _batteryLabel = lv_label_create(_batteryHud);
    lv_obj_set_style_text_font(_batteryLabel, &lv_font_montserrat_12,
                               LV_PART_MAIN);
    lv_obj_set_style_text_color(_batteryLabel, lv_color_hex(0xE0E0E0),
                                LV_PART_MAIN);
  }

  if (!visible) {
    lv_obj_add_flag(_batteryHud, LV_OBJ_FLAG_HIDDEN);
    return;
  }

  lv_obj_remove_flag(_batteryHud, LV_OBJ_FLAG_HIDDEN);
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
      lv_color_hex((isLow || clamped <= 15) ? 0xFF6B6B : 0xE0E0E0),
      LV_PART_MAIN);

  char buf[8];
  snprintf(buf, sizeof(buf), "%u%%", static_cast<unsigned>(clamped));
  lv_label_set_text(_batteryLabel, buf);
}

lv_obj_t* DisplayManager::addFaceTile(uint8_t colIndex) {
  if (_facesTileview == nullptr) {
    return nullptr;
  }

  lv_obj_t* tile = lv_tileview_add_tile(_facesTileview, colIndex, 0, LV_DIR_HOR);
  lv_obj_set_style_bg_color(tile, lv_color_hex(0x000000), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_pad_all(tile, 0, LV_PART_MAIN);
  lv_obj_set_style_border_width(tile, 0, LV_PART_MAIN);
  lv_obj_set_scrollbar_mode(tile, LV_SCROLLBAR_MODE_OFF);
  return tile;
}

void DisplayManager::setActiveFaceTile(lv_obj_t* tile, bool animate) {
  if (_facesTileview != nullptr && tile != nullptr) {
    lv_tileview_set_tile(_facesTileview, tile,
                         animate ? LV_ANIM_ON : LV_ANIM_OFF);
  }
}

lv_obj_t* DisplayManager::getActiveFaceTile() const {
  if (_facesTileview == nullptr) {
    return nullptr;
  }
  return lv_tileview_get_tile_active(_facesTileview);
}

bool DisplayManager::isFacesRowActive() const {
  if (_rootTileview == nullptr || _facesRowTile == nullptr) {
    return false;
  }
  return lv_tileview_get_tile_active(_rootTileview) == _facesRowTile;
}

void DisplayManager::showFacesRow(bool animate) {
  if (_rootTileview != nullptr && _facesRowTile != nullptr) {
    lv_tileview_set_tile(_rootTileview, _facesRowTile,
                         animate ? LV_ANIM_ON : LV_ANIM_OFF);
  }
}

void DisplayManager::showAppsRow(bool animate) {
  if (_rootTileview != nullptr && _appsRowTile != nullptr) {
    lv_tileview_set_tile(_rootTileview, _appsRowTile,
                         animate ? LV_ANIM_ON : LV_ANIM_OFF);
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

lv_obj_t* DisplayManager::getActiveTile() const {
  if (_tileview == nullptr) {
    return nullptr;
  }
  return lv_tileview_get_tile_active(_tileview);
}

uint32_t DisplayManager::lvglTickCb() {
  return millis();
}

void DisplayManager::lvglTouchCb(lv_indev_t* input, lv_indev_data_t* data) {
  constexpr uint8_t kFirstTouchRegister = 0x02;
  constexpr uint8_t kTouchBytes = 5;

  data->state = LV_INDEV_STATE_RELEASED;
  Wire.beginTransmission(display_config::kTouchAddress);
  Wire.write(kFirstTouchRegister);
  if (Wire.endTransmission(false) != 0 ||
      Wire.requestFrom(display_config::kTouchAddress, kTouchBytes) != kTouchBytes) {
    return;
  }

  const int points = Wire.read() & 0x0F;
  const int xHigh = Wire.read();
  const int xLow = Wire.read();
  const int yHigh = Wire.read();
  const int yLow = Wire.read();
  const int x = ((xHigh & 0x0F) << 8) | xLow;
  const int y = ((yHigh & 0x0F) << 8) | yLow;
  auto* self = static_cast<DisplayManager*>(lv_indev_get_user_data(input));
  if (self != nullptr && self->_displayAsleep) {
    return;
  }
  // LVGL maps the physical coordinates to the configured landscape rotation.
  if (points == 1 && (xHigh >> 6) != 1 &&
      x < display_config::kPhysicalWidth && y < display_config::kPhysicalHeight) {
    if (self != nullptr && self->_ignoreTouchUntilRelease) {
      self->_lastTouchMs = millis();
      return;
    }
    data->point = {x, y};
    data->state = LV_INDEV_STATE_PRESSED;
    if (self != nullptr) {
      self->_lastTouchMs = millis();
    }
  } else if (self != nullptr && points == 0) {
    self->_ignoreTouchUntilRelease = false;
  }
}

void DisplayManager::lvglFlushCb(lv_display_t* disp,
                                 const lv_area_t* area,
                                 uint8_t* pxMap) {
  auto* self = static_cast<DisplayManager*>(lv_display_get_user_data(disp));
  if (self != nullptr && self->_gfx != nullptr) {
    const int32_t srcW = lv_area_get_width(area);
    const int32_t srcH = lv_area_get_height(area);
    const lv_display_rotation_t rotation = lv_display_get_rotation(disp);

    if (rotation == LV_DISPLAY_ROTATION_0) {
      self->_gfx->draw16bitRGBBitmap(area->x1, area->y1,
                                     reinterpret_cast<uint16_t*>(pxMap),
                                     static_cast<uint32_t>(srcW),
                                     static_cast<uint32_t>(srcH));
    } else if (self->_rotBuf != nullptr) {
      lv_area_t rotArea = *area;
      lv_display_rotate_area(disp, &rotArea);
      const int32_t dstW = lv_area_get_width(&rotArea);
      const int32_t dstH = lv_area_get_height(&rotArea);

      lv_draw_rotate(pxMap, self->_rotBuf, srcW, srcH,
                     srcW * static_cast<int32_t>(sizeof(uint16_t)),
                     dstW * static_cast<int32_t>(sizeof(uint16_t)),
                     rotation, LV_COLOR_FORMAT_RGB565);

      self->_gfx->draw16bitRGBBitmap(rotArea.x1, rotArea.y1,
                                     reinterpret_cast<uint16_t*>(self->_rotBuf),
                                     static_cast<uint32_t>(dstW),
                                     static_cast<uint32_t>(dstH));
    }
  }
  lv_display_flush_ready(disp);
}

void DisplayManager::lvglRounderCb(lv_event_t* event) {
  auto* area = static_cast<lv_area_t*>(lv_event_get_param(event));
  if (area == nullptr) {
    return;
  }

  // O controlador CO5300 exige janelas alinhadas a coordenadas pares.
  // Como 456 e 280 sao pares, manter x1/y1 pares e x2/y2 impares preserva
  // o alinhamento tambem apos a rotacao 90/270 para o painel fisico 280x456.
  area->x1 &= ~1;
  area->y1 &= ~1;
  area->x2 |= 1;
  area->y2 |= 1;
}
