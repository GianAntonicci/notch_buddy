#include "screens/spotify_screen.h"

#include <JPEGDEC.h>
#include <esp_heap_caps.h>
#include <stdlib.h>
#include <string.h>

#include "config/display_config.h"

namespace {

constexpr uint32_t kColorBg = 0x000000;
constexpr uint32_t kColorCard = 0x141414;
constexpr uint32_t kColorBorder = 0x262626;
constexpr uint32_t kColorSpotifyGreen = 0x1DB954;
constexpr uint32_t kColorSpotifyGreenDark = 0x0D2B18;
constexpr uint32_t kColorWhite = 0xFFFFFF;
constexpr uint32_t kColorGrayLight = 0xB3B3B3;
constexpr uint32_t kColorGrayMuted = 0x6E6E6E;
constexpr uint32_t kColorTrackBg = 0x262626;
constexpr uint32_t kColorErrorBg = 0x331414;
constexpr uint32_t kColorErrorText = 0xFF6B6B;

constexpr int32_t kProgressBarMax = 1000;
constexpr uint32_t kProgressUiTickMs = 250;

struct CoverDecodeContext {
  uint16_t* dstPixels;
  int dstSize;
  int srcWidth;
  int srcHeight;
  int cropX;
  int cropY;
  int cropSize;
};

int coverJpegDrawCallback(JPEGDRAW* pDraw) {
  auto* ctx = static_cast<CoverDecodeContext*>(pDraw->pUser);
  if (ctx == nullptr || ctx->dstPixels == nullptr || ctx->cropSize <= 0) {
    return 0;
  }

  const int mcuX0 = pDraw->x;
  const int mcuY0 = pDraw->y;
  const int usedW = (pDraw->iWidthUsed > 0) ? pDraw->iWidthUsed : pDraw->iWidth;
  const int mcuX1 = mcuX0 + usedW;
  const int mcuY1 = mcuY0 + pDraw->iHeight;
  const int stride = pDraw->iWidth;

  if (mcuX1 <= ctx->cropX || mcuX0 >= ctx->cropX + ctx->cropSize ||
      mcuY1 <= ctx->cropY || mcuY0 >= ctx->cropY + ctx->cropSize) {
    return 1;
  }

  int dyMin = ((mcuY0 - ctx->cropY) * ctx->dstSize) / ctx->cropSize - 1;
  int dyMax = ((mcuY1 - ctx->cropY) * ctx->dstSize) / ctx->cropSize + 1;
  if (dyMin < 0) dyMin = 0;
  if (dyMax >= ctx->dstSize) dyMax = ctx->dstSize - 1;

  int dxMin = ((mcuX0 - ctx->cropX) * ctx->dstSize) / ctx->cropSize - 1;
  int dxMax = ((mcuX1 - ctx->cropX) * ctx->dstSize) / ctx->cropSize + 1;
  if (dxMin < 0) dxMin = 0;
  if (dxMax >= ctx->dstSize) dxMax = ctx->dstSize - 1;

  for (int dy = dyMin; dy <= dyMax; ++dy) {
    const int sy = ctx->cropY + (dy * ctx->cropSize) / ctx->dstSize;
    if (sy < mcuY0 || sy >= mcuY1) {
      continue;
    }

    const uint16_t* srcRow = pDraw->pPixels + (sy - mcuY0) * stride;
    uint16_t* dstRow = ctx->dstPixels + dy * ctx->dstSize;

    for (int dx = dxMin; dx <= dxMax; ++dx) {
      const int sx = ctx->cropX + (dx * ctx->cropSize) / ctx->dstSize;
      if (sx < mcuX0 || sx >= mcuX1) {
        continue;
      }
      dstRow[dx] = srcRow[sx - mcuX0];
    }
  }

  return 1;
}

}  // namespace

bool SpotifyScreen::create(lv_obj_t* parent) {
  if (parent == nullptr) {
    return false;
  }

  const size_t coverBytes =
      static_cast<size_t>(display_config::kSpotifyCoverSize) *
      display_config::kSpotifyCoverSize * sizeof(uint16_t);

  _coverPixels = static_cast<uint16_t*>(
      heap_caps_malloc(coverBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (_coverPixels == nullptr) {
    _coverPixels = static_cast<uint16_t*>(malloc(coverBytes));
  }
  if (_coverPixels == nullptr) {
    return false;
  }
  memset(_coverPixels, 0, coverBytes);

  _coverImgDsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  _coverImgDsc.header.cf = LV_COLOR_FORMAT_RGB565;
  _coverImgDsc.header.flags = 0;
  _coverImgDsc.header.w = display_config::kSpotifyCoverSize;
  _coverImgDsc.header.h = display_config::kSpotifyCoverSize;
  _coverImgDsc.header.stride =
      display_config::kSpotifyCoverSize * sizeof(uint16_t);
  _coverImgDsc.data_size = coverBytes;
  _coverImgDsc.data = reinterpret_cast<const uint8_t*>(_coverPixels);

  _root = parent;
  lv_obj_set_style_bg_color(_root, lv_color_hex(kColorBg), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(_root, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_pad_all(_root, 0, LV_PART_MAIN);

  // Layout em modo paisagem (456x280):
  // - Esquerda: capa do album 192x192 centralizada verticalmente (x = 24, y = 44)
  // - Direita: cabecalho, titulo, artista, status, barra de progresso e tempos (x = 232..434)
  constexpr int32_t kCoverX = 24;
  constexpr int32_t kRightX = 232;
  constexpr int32_t kRightWidth = 202;
  constexpr int32_t kRightMargin = 22;

  // Moldura da capa do album (192x192, cantos arredondados)
  _coverBox = lv_obj_create(_root);
  lv_obj_set_size(_coverBox, display_config::kSpotifyCoverSize,
                  display_config::kSpotifyCoverSize);
  lv_obj_align(_coverBox, LV_ALIGN_LEFT_MID, kCoverX, 0);
  lv_obj_set_style_radius(_coverBox, 16, LV_PART_MAIN);
  lv_obj_set_style_clip_corner(_coverBox, true, LV_PART_MAIN);
  lv_obj_set_style_bg_color(_coverBox, lv_color_hex(kColorCard), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(_coverBox, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_border_color(_coverBox, lv_color_hex(kColorBorder),
                                LV_PART_MAIN);
  lv_obj_set_style_border_width(_coverBox, 1, LV_PART_MAIN);
  lv_obj_set_style_pad_all(_coverBox, 0, LV_PART_MAIN);
  lv_obj_clear_flag(_coverBox, LV_OBJ_FLAG_SCROLLABLE);

  _coverPlaceholder = lv_label_create(_coverBox);
  lv_label_set_text(_coverPlaceholder, LV_SYMBOL_AUDIO);
  lv_obj_center(_coverPlaceholder);
  lv_obj_set_style_text_font(_coverPlaceholder, &lv_font_montserrat_22,
                             LV_PART_MAIN);
  lv_obj_set_style_text_color(_coverPlaceholder, lv_color_hex(kColorGrayMuted),
                              LV_PART_MAIN);

  _coverImage = lv_image_create(_coverBox);
  lv_obj_set_size(_coverImage, display_config::kSpotifyCoverSize,
                  display_config::kSpotifyCoverSize);
  lv_obj_center(_coverImage);
  lv_obj_add_flag(_coverImage, LV_OBJ_FLAG_HIDDEN);

  // Cabecalho na coluna direita (y = 44)
  lv_obj_t* header = lv_obj_create(_root);
  lv_obj_set_size(header, kRightWidth, 20);
  lv_obj_set_pos(header, kRightX, 44);
  lv_obj_set_style_bg_opa(header, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_width(header, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_all(header, 0, LV_PART_MAIN);
  lv_obj_clear_flag(header, LV_OBJ_FLAG_SCROLLABLE);

  _headerDot = lv_obj_create(header);
  lv_obj_set_size(_headerDot, 8, 8);
  lv_obj_align(_headerDot, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_set_style_radius(_headerDot, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_bg_color(_headerDot, lv_color_hex(kColorSpotifyGreen),
                            LV_PART_MAIN);
  lv_obj_set_style_bg_opa(_headerDot, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_border_width(_headerDot, 0, LV_PART_MAIN);

  lv_obj_t* brandLabel = lv_label_create(header);
  lv_label_set_text(brandLabel, "SPOTIFY");
  lv_obj_align(brandLabel, LV_ALIGN_LEFT_MID, 14, 0);
  lv_obj_set_style_text_font(brandLabel, &lv_font_montserrat_12, LV_PART_MAIN);
  lv_obj_set_style_text_color(brandLabel, lv_color_hex(kColorSpotifyGreen),
                              LV_PART_MAIN);

  _headerStateLabel = lv_label_create(header);
  lv_label_set_text(_headerStateLabel, "WI-FI");
  lv_obj_align(_headerStateLabel, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_set_style_text_font(_headerStateLabel, &lv_font_montserrat_12,
                             LV_PART_MAIN);
  lv_obj_set_style_text_color(_headerStateLabel, lv_color_hex(kColorGrayMuted),
                              LV_PART_MAIN);

  // Titulo da musica (y = 74)
  _titleLabel = lv_label_create(_root);
  lv_obj_set_width(_titleLabel, kRightWidth);
  lv_obj_set_pos(_titleLabel, kRightX, 74);
  lv_label_set_long_mode(_titleLabel, LV_LABEL_LONG_SCROLL_CIRCULAR);
  lv_obj_set_style_text_align(_titleLabel, LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
  lv_obj_set_style_text_font(_titleLabel, &lv_font_montserrat_22, LV_PART_MAIN);
  lv_obj_set_style_text_color(_titleLabel, lv_color_hex(kColorWhite),
                              LV_PART_MAIN);
  lv_label_set_text(_titleLabel, "Conectando...");

  // Nome do artista (y = 106)
  _artistLabel = lv_label_create(_root);
  lv_obj_set_width(_artistLabel, kRightWidth);
  lv_obj_set_pos(_artistLabel, kRightX, 106);
  lv_label_set_long_mode(_artistLabel, LV_LABEL_LONG_SCROLL_CIRCULAR);
  lv_obj_set_style_text_align(_artistLabel, LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
  lv_obj_set_style_text_font(_artistLabel, &lv_font_montserrat_16,
                             LV_PART_MAIN);
  lv_obj_set_style_text_color(_artistLabel, lv_color_hex(kColorGrayLight),
                              LV_PART_MAIN);
  lv_label_set_text(_artistLabel, "Aguardando Wi-Fi");

  // Pill de estado (Tocando / Pausado / etc., y = 140)
  _statusPill = lv_obj_create(_root);
  lv_obj_set_size(_statusPill, LV_SIZE_CONTENT, 24);
  lv_obj_set_pos(_statusPill, kRightX, 140);
  lv_obj_set_style_radius(_statusPill, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_border_width(_statusPill, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_hor(_statusPill, 12, LV_PART_MAIN);
  lv_obj_set_style_pad_ver(_statusPill, 4, LV_PART_MAIN);
  lv_obj_clear_flag(_statusPill, LV_OBJ_FLAG_SCROLLABLE);

  _statusPillLabel = lv_label_create(_statusPill);
  lv_obj_center(_statusPillLabel);
  lv_obj_set_style_text_font(_statusPillLabel, &lv_font_montserrat_12,
                             LV_PART_MAIN);

  // Barra de progresso (y = 192)
  _progressBar = lv_bar_create(_root);
  lv_obj_set_size(_progressBar, kRightWidth, 8);
  lv_obj_set_pos(_progressBar, kRightX, 192);
  lv_bar_set_range(_progressBar, 0, kProgressBarMax);
  lv_bar_set_value(_progressBar, 0, LV_ANIM_OFF);
  lv_obj_set_style_radius(_progressBar, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_radius(_progressBar, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(_progressBar, lv_color_hex(kColorTrackBg),
                            LV_PART_MAIN);
  lv_obj_set_style_bg_opa(_progressBar, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(_progressBar, lv_color_hex(kColorSpotifyGreen),
                            LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(_progressBar, LV_OPA_COVER, LV_PART_INDICATOR);

  // Tempos (decorrido a esquerda, duracao total a direita, y = 208)
  _elapsedLabel = lv_label_create(_root);
  lv_obj_set_pos(_elapsedLabel, kRightX, 208);
  lv_obj_set_style_text_font(_elapsedLabel, &lv_font_montserrat_14,
                             LV_PART_MAIN);
  lv_obj_set_style_text_color(_elapsedLabel, lv_color_hex(kColorGrayLight),
                              LV_PART_MAIN);
  lv_label_set_text(_elapsedLabel, "00:00");

  _durationLabel = lv_label_create(_root);
  lv_obj_align(_durationLabel, LV_ALIGN_TOP_RIGHT, -kRightMargin, 208);
  lv_obj_set_style_text_font(_durationLabel, &lv_font_montserrat_14,
                             LV_PART_MAIN);
  lv_obj_set_style_text_color(_durationLabel, lv_color_hex(kColorGrayLight),
                              LV_PART_MAIN);
  lv_label_set_text(_durationLabel, "00:00");

  showWifiConnecting();
  return true;
}

void SpotifyScreen::showWifiConnecting() {
  _hasTrack = false;
  _isPlaying = false;
  _syncedProgressMs = 0;
  _durationMs = 0;
  clearCover();

  lv_label_set_text(_headerStateLabel, LV_SYMBOL_WIFI " BUSCANDO");
  lv_obj_set_style_text_color(_headerStateLabel, lv_color_hex(kColorGrayMuted),
                              LV_PART_MAIN);
  lv_obj_set_style_bg_color(_headerDot, lv_color_hex(kColorGrayMuted),
                            LV_PART_MAIN);

  _lastTitle = "Conectando...";
  _lastArtist = "Aguardando Wi-Fi";
  lv_label_set_text(_titleLabel, _lastTitle.c_str());
  lv_label_set_text(_artistLabel, _lastArtist.c_str());
  setStatusPill("AGUARDANDO REDE", kColorCard, kColorGrayLight);
  updateProgressUi(0, 0);
}

void SpotifyScreen::update(SpotifyStatus status,
                           const SpotifyTrack& track,
                           uint32_t nowMs) {
  _lastSyncMs = nowMs;

  if (status == SpotifyStatus::Ok && track.hasTrack) {
    _hasTrack = true;
    _isPlaying = track.isPlaying;
    _syncedProgressMs = track.progressMs;
    _durationMs = track.durationMs;

    const String cleanTitle = sanitizeForLvglFont(track.title);
    const String cleanArtist =
        track.artist.isEmpty() ? String("Artista desconhecido")
                               : sanitizeForLvglFont(track.artist);

    if (cleanTitle != _lastTitle) {
      _lastTitle = cleanTitle;
      lv_label_set_text(_titleLabel, _lastTitle.c_str());
    }
    if (cleanArtist != _lastArtist) {
      _lastArtist = cleanArtist;
      lv_label_set_text(_artistLabel, _lastArtist.c_str());
    }

    if (_isPlaying) {
      lv_label_set_text(_headerStateLabel, "AO VIVO");
      lv_obj_set_style_text_color(_headerStateLabel,
                                  lv_color_hex(kColorSpotifyGreen),
                                  LV_PART_MAIN);
      lv_obj_set_style_bg_color(_headerDot, lv_color_hex(kColorSpotifyGreen),
                                LV_PART_MAIN);
      lv_obj_set_style_bg_color(_progressBar, lv_color_hex(kColorSpotifyGreen),
                                LV_PART_INDICATOR);
      setStatusPill(LV_SYMBOL_PLAY " TOCANDO", kColorSpotifyGreenDark,
                    kColorSpotifyGreen);
    } else {
      lv_label_set_text(_headerStateLabel, "PAUSADO");
      lv_obj_set_style_text_color(_headerStateLabel,
                                  lv_color_hex(kColorGrayLight), LV_PART_MAIN);
      lv_obj_set_style_bg_color(_headerDot, lv_color_hex(kColorGrayMuted),
                                LV_PART_MAIN);
      lv_obj_set_style_bg_color(_progressBar, lv_color_hex(kColorGrayLight),
                                LV_PART_INDICATOR);
      setStatusPill(LV_SYMBOL_PAUSE " PAUSADO", kColorCard, kColorGrayLight);
    }

    updateProgressUi(_syncedProgressMs, _durationMs);
    return;
  }

  // Estados sem faixa ativa
  _hasTrack = false;
  _isPlaying = false;
  _syncedProgressMs = 0;
  _durationMs = 0;

  if (status == SpotifyStatus::NoContent || status == SpotifyStatus::Ok) {
    clearCover();
    lv_label_set_text(_headerStateLabel, "IDLE");
    lv_obj_set_style_text_color(_headerStateLabel,
                                lv_color_hex(kColorGrayMuted), LV_PART_MAIN);
    lv_obj_set_style_bg_color(_headerDot, lv_color_hex(kColorGrayMuted),
                              LV_PART_MAIN);
    _lastTitle = "Nada tocando";
    _lastArtist = "Inicie no Spotify";
    lv_label_set_text(_titleLabel, _lastTitle.c_str());
    lv_label_set_text(_artistLabel, _lastArtist.c_str());
    setStatusPill("SEM REPRODUCAO", kColorCard, kColorGrayMuted);
    updateProgressUi(0, 0);
  } else if (status == SpotifyStatus::WifiDisconnected) {
    showWifiConnecting();
  } else if (status == SpotifyStatus::RateLimited) {
    lv_label_set_text(_headerStateLabel, "LIMITE");
    lv_obj_set_style_text_color(_headerStateLabel,
                                lv_color_hex(kColorErrorText), LV_PART_MAIN);
    lv_obj_set_style_bg_color(_headerDot, lv_color_hex(kColorErrorText),
                              LV_PART_MAIN);
    setStatusPill("AGUARDANDO API", kColorErrorBg, kColorErrorText);
  } else if (status == SpotifyStatus::AuthFailed) {
    clearCover();
    lv_label_set_text(_headerStateLabel, "AUTH");
    lv_obj_set_style_text_color(_headerStateLabel,
                                lv_color_hex(kColorErrorText), LV_PART_MAIN);
    lv_obj_set_style_bg_color(_headerDot, lv_color_hex(kColorErrorText),
                              LV_PART_MAIN);
    _lastTitle = "Erro OAuth2";
    _lastArtist = "Verifique secrets.h";
    lv_label_set_text(_titleLabel, _lastTitle.c_str());
    lv_label_set_text(_artistLabel, _lastArtist.c_str());
    setStatusPill("FALHA NO TOKEN", kColorErrorBg, kColorErrorText);
    updateProgressUi(0, 0);
  } else {
    lv_label_set_text(_headerStateLabel, "ERRO");
    lv_obj_set_style_text_color(_headerStateLabel,
                                lv_color_hex(kColorErrorText), LV_PART_MAIN);
    lv_obj_set_style_bg_color(_headerDot, lv_color_hex(kColorErrorText),
                              LV_PART_MAIN);
    setStatusPill("ERRO DE REDE", kColorErrorBg, kColorErrorText);
  }
}

bool SpotifyScreen::setCoverJpeg(const uint8_t* jpegData, size_t jpegSize) {
  if (_coverPixels == nullptr || jpegData == nullptr || jpegSize < 4) {
    return false;
  }

  auto* decoder = new JPEGDEC();
  if (decoder == nullptr) {
    return false;
  }

  bool ok = false;
  if (decoder->openRAM(const_cast<uint8_t*>(jpegData),
                       static_cast<int>(jpegSize), coverJpegDrawCallback)) {
    const int origW = decoder->getWidth();
    const int origH = decoder->getHeight();

    if (origW > 0 && origH > 0) {
      int decodeOpts = 0;
      int srcW = origW;
      int srcH = origH;

      const int targetSize = display_config::kSpotifyCoverSize;
      if (origW >= targetSize * 2 && origH >= targetSize * 2) {
        decodeOpts = JPEG_SCALE_HALF;
        srcW = origW / 2;
        srcH = origH / 2;
      }

      const int cropSize = (srcW < srcH) ? srcW : srcH;
      CoverDecodeContext ctx = {};
      ctx.dstPixels = _coverPixels;
      ctx.dstSize = targetSize;
      ctx.srcWidth = srcW;
      ctx.srcHeight = srcH;
      ctx.cropX = (srcW - cropSize) / 2;
      ctx.cropY = (srcH - cropSize) / 2;
      ctx.cropSize = cropSize;

      decoder->setUserPointer(&ctx);
      decoder->setPixelType(RGB565_LITTLE_ENDIAN);

      if (decoder->decode(0, 0, decodeOpts)) {
        ok = true;
      }
    }
    decoder->close();
  }

  delete decoder;

  if (!ok) {
    return false;
  }

  _hasCover = true;
  lv_image_set_src(_coverImage, &_coverImgDsc);
  lv_obj_clear_flag(_coverImage, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(_coverPlaceholder, LV_OBJ_FLAG_HIDDEN);
  lv_obj_invalidate(_coverImage);
  return true;
}

void SpotifyScreen::clearCover() {
  if (!_hasCover) {
    return;
  }
  _hasCover = false;
  lv_obj_add_flag(_coverImage, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(_coverPlaceholder, LV_OBJ_FLAG_HIDDEN);
}

void SpotifyScreen::tick(uint32_t nowMs) {
  if (!_hasTrack || !_isPlaying || _durationMs == 0) {
    return;
  }
  if (nowMs - _lastTickUiMs < kProgressUiTickMs) {
    return;
  }
  _lastTickUiMs = nowMs;

  uint32_t estimatedMs = _syncedProgressMs + (nowMs - _lastSyncMs);
  if (estimatedMs > _durationMs) {
    estimatedMs = _durationMs;
  }
  updateProgressUi(estimatedMs, _durationMs);
}

void SpotifyScreen::updateProgressUi(uint32_t progressMs, uint32_t durationMs) {
  int32_t barValue = 0;
  if (durationMs > 0) {
    const uint64_t scaled =
        (static_cast<uint64_t>(progressMs) * kProgressBarMax) / durationMs;
    barValue = (scaled > kProgressBarMax) ? kProgressBarMax
                                          : static_cast<int32_t>(scaled);
  }

  if (barValue != _lastDisplayedBarValue) {
    _lastDisplayedBarValue = barValue;
    lv_bar_set_value(_progressBar, barValue, LV_ANIM_OFF);
  }

  const int32_t elapsedSec = static_cast<int32_t>(progressMs / 1000UL);
  if (elapsedSec != _lastDisplayedElapsedSec) {
    _lastDisplayedElapsedSec = elapsedSec;
    lv_label_set_text(_elapsedLabel, formatTimeMs(progressMs).c_str());
  }

  const int32_t durationSec = static_cast<int32_t>(durationMs / 1000UL);
  if (durationSec != _lastDisplayedDurationSec) {
    _lastDisplayedDurationSec = durationSec;
    lv_label_set_text(_durationLabel, formatTimeMs(durationMs).c_str());
  }
}

void SpotifyScreen::setStatusPill(const char* text,
                                  uint32_t bgHex,
                                  uint32_t textHex) {
  lv_obj_set_style_bg_color(_statusPill, lv_color_hex(bgHex), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(_statusPill, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_text_color(_statusPillLabel, lv_color_hex(textHex),
                              LV_PART_MAIN);
  lv_label_set_text(_statusPillLabel, text);
}

String SpotifyScreen::formatTimeMs(uint32_t timeMs) {
  const uint32_t totalSeconds = timeMs / 1000UL;
  const uint32_t minutes = totalSeconds / 60UL;
  const uint32_t seconds = totalSeconds % 60UL;

  char buffer[16];
  snprintf(buffer, sizeof(buffer), "%02lu:%02lu",
           static_cast<unsigned long>(minutes),
           static_cast<unsigned long>(seconds));
  return String(buffer);
}

String SpotifyScreen::sanitizeForLvglFont(const String& utf8) {
  String out;
  out.reserve(utf8.length());

  const size_t len = utf8.length();
  for (size_t i = 0; i < len; ++i) {
    const uint8_t c = static_cast<uint8_t>(utf8[i]);
    if (c < 0x80) {
      out += static_cast<char>(c);
      continue;
    }

    // Converte caracteres acentuados Latin-1 (UTF-8 0xC3 0x80..0xBF) para ASCII
    if (c == 0xC3 && i + 1 < len) {
      const uint8_t next = static_cast<uint8_t>(utf8[++i]);
      switch (next) {
        case 0x80: case 0x81: case 0x82: case 0x83: case 0x84: case 0x85:
          out += 'A'; break;
        case 0x87:
          out += 'C'; break;
        case 0x88: case 0x89: case 0x8A: case 0x8B:
          out += 'E'; break;
        case 0x8C: case 0x8D: case 0x8E: case 0x8F:
          out += 'I'; break;
        case 0x91:
          out += 'N'; break;
        case 0x92: case 0x93: case 0x94: case 0x95: case 0x96:
          out += 'O'; break;
        case 0x99: case 0x9A: case 0x9B: case 0x9C:
          out += 'U'; break;
        case 0x9D:
          out += 'Y'; break;
        case 0xA0: case 0xA1: case 0xA2: case 0xA3: case 0xA4: case 0xA5:
          out += 'a'; break;
        case 0xA7:
          out += 'c'; break;
        case 0xA8: case 0xA9: case 0xAA: case 0xAB:
          out += 'e'; break;
        case 0xAC: case 0xAD: case 0xAE: case 0xAF:
          out += 'i'; break;
        case 0xB1:
          out += 'n'; break;
        case 0xB2: case 0xB3: case 0xB4: case 0xB5: case 0xB6:
          out += 'o'; break;
        case 0xB9: case 0xBA: case 0xBB: case 0xBC:
          out += 'u'; break;
        case 0xBD: case 0xBF:
          out += 'y'; break;
        default:
          break;
      }
      continue;
    }

    // Travessoes / aspas tipograficas comuns em titulos do Spotify (0xE2 0x80 xx)
    if (c == 0xE2 && i + 2 < len && static_cast<uint8_t>(utf8[i + 1]) == 0x80) {
      const uint8_t b2 = static_cast<uint8_t>(utf8[i + 2]);
      i += 2;
      if (b2 == 0x93 || b2 == 0x94) {
        out += '-';
      } else if (b2 == 0x98 || b2 == 0x99) {
        out += '\'';
      } else if (b2 == 0x9C || b2 == 0x9D) {
        out += '"';
      } else if (b2 == 0xA6) {
        out += "...";
      }
      continue;
    }

    // Pula bytes extras de sequencias UTF-8 nao suportadas pela fonte padrao
    if ((c & 0xE0) == 0xC0) {
      i += 1;
    } else if ((c & 0xF0) == 0xE0) {
      i += 2;
    } else if ((c & 0xF8) == 0xF0) {
      i += 3;
    }
  }

  return out;
}
