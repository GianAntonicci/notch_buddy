#pragma once

#include <stdint.h>

// ============================================================================
// Waveshare ESP32-S3-Touch-AMOLED-1.64 (280x456, CO5300 QSPI + FT3168 I2C)
// ============================================================================
// Defina 1 para revisao de placa V1.1 (serigrafia na lateral direita: CS=46)
// Defina 0 para revisao de placa V1.0 (serigrafia no topo: CS=9)
#ifndef WAVESHARE_AMOLED_164_V1_1
#define WAVESHARE_AMOLED_164_V1_1 1
#endif

namespace display_config {

// Modo retrato obrigatorio para todas as telas (280x456)
constexpr uint16_t kWidth = 280;
constexpr uint16_t kHeight = 456;
static_assert(kHeight > kWidth,
              "Display must remain configured in portrait mode (280x456)");

// Offsets de janela do painel CO5300 280x456 (ajuste se houver deslocamento lateral)
constexpr int16_t kColOffset1 = 20;
constexpr int16_t kRowOffset1 = 0;
constexpr int16_t kColOffset2 = 0;
constexpr int16_t kRowOffset2 = 0;
// 0 = retrato padrao (280x456); use 2 apenas se quiser inverter 180 graus em retrato
constexpr uint8_t kRotation = 0;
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

// Pinos I2C do touch capacitivo (FT3168) para integracao futura de gestos/swipe
constexpr int8_t kPinTouchSda = 47;
constexpr int8_t kPinTouchScl = 48;
constexpr int8_t kPinTouchInt = 18;

// Dimensao da capa do album na tela do Spotify (quadrada, cabe com folga nos 280px)
constexpr uint16_t kSpotifyCoverSize = 220;
constexpr size_t kSpotifyMaxJpegBytes = 96 * 1024;

// Buffer parcial de renderizacao do LVGL (multiplo par de linhas para CO5300)
constexpr uint16_t kLvglBufferLines = 40;

}  // namespace display_config
