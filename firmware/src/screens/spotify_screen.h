#pragma once

#include <Arduino.h>
#include <lvgl.h>
#include <stdint.h>

#include "services/spotify_service.h"

class SpotifyScreen {
 public:
  bool create(lv_obj_t* parent);
  void showWifiConnecting();
  void update(SpotifyStatus status, const SpotifyTrack& track, uint32_t nowMs);
  bool setCoverJpeg(const uint8_t* jpegData, size_t jpegSize);
  void clearCover();
  void tick(uint32_t nowMs);

 private:
  void updateProgressUi(uint32_t progressMs, uint32_t durationMs);
  void setStatusPill(const char* text, uint32_t bgHex, uint32_t textHex);
  static String formatTimeMs(uint32_t timeMs);
  static String sanitizeForLvglFont(const String& utf8);

  lv_obj_t* _root = nullptr;
  lv_obj_t* _headerDot = nullptr;
  lv_obj_t* _headerStateLabel = nullptr;

  lv_obj_t* _coverBox = nullptr;
  lv_obj_t* _coverImage = nullptr;
  lv_obj_t* _coverPlaceholder = nullptr;

  lv_obj_t* _titleLabel = nullptr;
  lv_obj_t* _artistLabel = nullptr;

  lv_obj_t* _statusPill = nullptr;
  lv_obj_t* _statusPillLabel = nullptr;

  lv_obj_t* _progressBar = nullptr;
  lv_obj_t* _elapsedLabel = nullptr;
  lv_obj_t* _durationLabel = nullptr;

  uint16_t* _coverPixels = nullptr;
  lv_image_dsc_t _coverImgDsc = {};
  bool _hasCover = false;

  String _lastTitle;
  String _lastArtist;
  bool _hasTrack = false;
  bool _isPlaying = false;
  uint32_t _syncedProgressMs = 0;
  uint32_t _durationMs = 0;
  uint32_t _lastSyncMs = 0;
  uint32_t _lastTickUiMs = 0;
  int32_t _lastDisplayedBarValue = -1;
  int32_t _lastDisplayedElapsedSec = -1;
  int32_t _lastDisplayedDurationSec = -1;
};
