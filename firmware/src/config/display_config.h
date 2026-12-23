#pragma once

#include <lvgl.h>
#include <stddef.h>
#include <stdint.h>

// ============================================================================
// Waveshare ESP32-S3-Touch-AMOLED-1.64 (Painel fisico 280x456 -> Paisagem 456x280)
// ============================================================================
// Defina 1 para revisao de placa V1.1 (serigrafia na lateral direita: CS=46)
// Defina 0 para revisao de placa V1.0 (serigrafia no topo: CS=9)
#ifndef WAVESHARE_AMOLED_164_V1_1
#define WAVESHARE_AMOLED_164_V1_1 1
#endif

namespace display_config {

// Dimensoes fisicas nativas do controlador CO5300
constexpr uint16_t kPhysicalWidth = 280;
constexpr uint16_t kPhysicalHeight = 456;

// Modo paisagem obrigatorio para todas as telas (456x280)
constexpr uint16_t kWidth = 456;
constexpr uint16_t kHeight = 280;
static_assert(kWidth > kHeight,
              "Display must remain configured in landscape mode (456x280)");

// Rotacao LVGL sobre o painel fisico CO5300 (CO5300 nao suporta rotacao 90 em HW).
// Use LV_DISPLAY_ROTATION_90 ou LV_DISPLAY_ROTATION_270 conforme o lado do cabo USB-C.
constexpr lv_display_rotation_t kLvglRotation = LV_DISPLAY_ROTATION_270;

// Offsets de janela do painel CO5300 (ajuste se houver deslocamento de borda)
constexpr int16_t kColOffset1 = 20;
constexpr int16_t kRowOffset1 = 0;
constexpr int16_t kColOffset2 = 0;
constexpr int16_t kRowOffset2 = 0;
constexpr uint8_t kHardwareRotation = 0;
constexpr uint8_t kDefaultBrightness = 220;

// Pinos QSPI do display AMOLED (CO5300)
#if WAVESHARE_AMOLED_164_V1_1
constexpr int8_t kPinCs = 46;
constexpr int8_t kPinTe = 45;
#else
constexpr int8_t kPinCs = 9;
constexpr int8_t kPinTe = -1;
#endif

constexpr int8_t kPinSclk = 10;
constexpr int8_t kPinSdio0 = 11;
constexpr int8_t kPinSdio1 = 12;
constexpr int8_t kPinSdio2 = 13;
constexpr int8_t kPinSdio3 = 14;
constexpr int8_t kPinReset = 21;

// Pinos I2C do touch capacitivo (FT3168)
constexpr int8_t kPinTouchSda = 47;
constexpr int8_t kPinTouchScl = 48;
constexpr int8_t kPinTouchInt = 18;
constexpr uint8_t kTouchAddress = 0x38;

// Pino ADC de monitoramento de bateria LiPo (BAT_ADC)
constexpr int8_t kPinBatteryAdc = 4;

// Dimensao da capa do album na tela do Spotify em paisagem (192x192)
constexpr uint16_t kSpotifyCoverSize = 192;
constexpr size_t kSpotifyMaxJpegBytes = 96 * 1024;

// Buffer parcial de renderizacao do LVGL (multiplo par de linhas para CO5300)
constexpr uint16_t kLvglBufferLines = 40;

}  // namespace display_config
