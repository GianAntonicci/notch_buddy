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
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
  };

  _rootTileview = lv_tileview_create(screen);
  lv_obj_set_size(_rootTileview, display_config::kWidth, display_config::kHeight);
  styleBlackContainer(_rootTileview);

  _facesRowTile = lv_tileview_add_tile(_rootTileview, 0, 0, LV_DIR_BOTTOM);
  styleBlackContainer(_facesRowTile);

  _appsRowTile = lv_tileview_add_tile(_rootTileview, 0, 1, LV_DIR_TOP);
  styleBlackContainer(_appsRowTile);

  _facesTileview = lv_tileview_create(_facesRowTile);
  lv_obj_set_size(_facesTileview, display_config::kWidth, display_config::kHeight);
  styleBlackContainer(_facesTileview);

  _tileview = lv_tileview_create(_appsRowTile);
  lv_obj_set_size(_tileview, display_config::kWidth, display_config::kHeight);
  styleBlackContainer(_tileview);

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
      lv_indev_add_event_cb(touch, lvglGestureCb, LV_EVENT_GESTURE, this);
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
  if (_gfx == nullptr || _bus == nullptr || _displayAsleep) {
    return;
  }
  _displayAsleep = true;
  _bus->beginWrite();
  _bus->writeC8D8(CO5300_W_WDBRIGHTNESSVALNOR, 0);
  _bus->writeCommand(CO5300_C_DISPOFF);
  _bus->endWrite();
  delay(CO5300_SLPIN_DELAY);

  _bus->beginWrite();
  _bus->writeCommand(CO5300_C_SLPIN);
  _bus->endWrite();
  delay(CO5300_SLPIN_DELAY);
}

void DisplayManager::wakeDisplay(uint8_t brightness) {
  if (_gfx == nullptr || _bus == nullptr || !_displayAsleep) {
    return;
  }
  // Arduino_CO5300::displayOn() envia DISPON antes de SLPOUT, o que o CO5300
  // ignora enquanto esta em sleep. Enviamos a sequencia MIPI-DCS correta.
  _bus->beginWrite();
  _bus->writeCommand(CO5300_C_SLPOUT);
  _bus->endWrite();
  delay(CO5300_SLPOUT_DELAY);

  _bus->beginWrite();
  _bus->writeC8D8(CO5300_W_WCTRLD1, 0x20);
  _bus->writeCommand(CO5300_C_DISPON);
  _bus->writeC8D8(CO5300_W_WDBRIGHTNESSVALNOR, brightness);
  _bus->endWrite();
  delay(10);

  _displayAsleep = false;
  _ignoreTouchUntilRelease = true;
  _lastTouchMs = millis();
  lv_obj_invalidate(lv_screen_active());
  lv_refr_now(_disp);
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
  lv_obj_remove_flag(tile, LV_OBJ_FLAG_SCROLLABLE);
  return tile;
}

void DisplayManager::setActiveFaceTile(lv_obj_t* tile, bool /*animate*/) {
  if (_facesTileview != nullptr && tile != nullptr) {
    lv_tileview_set_tile(_facesTileview, tile, LV_ANIM_OFF);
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

void DisplayManager::showFacesRow(bool /*animate*/) {
  if (_rootTileview != nullptr && _facesRowTile != nullptr) {
    lv_tileview_set_tile(_rootTileview, _facesRowTile, LV_ANIM_OFF);
  }
}

void DisplayManager::showAppsRow(bool /*animate*/) {
  if (_rootTileview != nullptr && _appsRowTile != nullptr) {
    lv_tileview_set_tile(_rootTileview, _appsRowTile, LV_ANIM_OFF);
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
  lv_obj_remove_flag(tile, LV_OBJ_FLAG_SCROLLABLE);
  return tile;
}

void DisplayManager::setActiveTile(lv_obj_t* tile, bool /*animate*/) {
  if (_tileview != nullptr && tile != nullptr) {
    lv_tileview_set_tile(_tileview, tile, LV_ANIM_OFF);
  }
}

void DisplayManager::stepHorizontalTile(lv_obj_t* tileview, int delta) {
  if (tileview == nullptr) {
    return;
  }
  const uint32_t count = lv_obj_get_child_count(tileview);
  if (count <= 1) {
    return;
  }
  lv_obj_t* active = lv_tileview_get_tile_active(tileview);
  uint32_t currentIdx = 0;
  for (uint32_t i = 0; i < count; ++i) {
    if (lv_obj_get_child(tileview, static_cast<int32_t>(i)) == active) {
      currentIdx = i;
      break;
    }
  }
  const uint32_t nextIdx =
      (delta >= 0) ? ((currentIdx + 1) % count)
                   : ((currentIdx + count - 1) % count);
  lv_obj_t* nextTile = lv_obj_get_child(tileview, static_cast<int32_t>(nextIdx));
  if (nextTile != nullptr) {
    lv_tileview_set_tile(tileview, nextTile, LV_ANIM_OFF);
  }
}

void DisplayManager::handleSwipe(lv_dir_t dir) {
  switch (dir) {
    case LV_DIR_LEFT:
      stepHorizontalTile(isFacesRowActive() ? _facesTileview : _tileview, +1);
      break;
    case LV_DIR_RIGHT:
      stepHorizontalTile(isFacesRowActive() ? _facesTileview : _tileview, -1);
      break;
    case LV_DIR_TOP:
      if (isFacesRowActive() && _tileview != nullptr &&
          lv_obj_get_child_count(_tileview) > 0) {
        showAppsRow(false);
      }
      break;
    case LV_DIR_BOTTOM:
      if (!isFacesRowActive() && _facesTileview != nullptr &&
          lv_obj_get_child_count(_facesTileview) > 0) {
        showFacesRow(false);
      }
      break;
    default:
      break;
  }
}

void DisplayManager::lvglGestureCb(lv_event_t* event) {
  auto* self = static_cast<DisplayManager*>(lv_event_get_user_data(event));
  lv_indev_t* indev = lv_indev_active();
  if (self == nullptr || indev == nullptr || self->_displayAsleep) {
    return;
  }
  const lv_dir_t dir = lv_indev_get_gesture_dir(indev);
  lv_indev_wait_release(indev);
  self->handleSwipe(dir);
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
