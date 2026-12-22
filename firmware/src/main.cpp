#include <Arduino.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <stdlib.h>

#include "config/display_config.h"
#include "display/display_manager.h"
#include "screens/github_screen.h"
#include "screens/spotify_screen.h"
#include "secrets.h"
#include "services/spotify_service.h"

namespace {

constexpr uint32_t kSpotifyPollIntervalMs = 5000;
constexpr uint32_t kWifiLogIntervalMs = 2000;
constexpr uint32_t kWifiReconnectIntervalMs = 10000;
constexpr uint32_t kWorkerStackBytes = 12288;
constexpr uint32_t kGitHubPollIntervalMs = 5 * 60 * 1000;
constexpr uint32_t kGitHubRetryIntervalMs = 60 * 1000;

DisplayManager display;
SpotifyScreen spotifyScreen;
SpotifyService spotify;
GitHubScreen githubScreen;
GitHubService github(GITHUB_USERNAME, GITHUB_TOKEN);
QueueHandle_t githubUpdates = nullptr;

struct SharedSpotifyState {
  bool hasTrackUpdate = false;
  SpotifyStatus status = SpotifyStatus::WifiDisconnected;
  SpotifyTrack track;
  int lastHttpCode = 0;

  bool clearCover = false;
  uint8_t* coverJpeg = nullptr;
  size_t coverJpegSize = 0;
};

SemaphoreHandle_t stateMutex = nullptr;
SharedSpotifyState sharedState;

void githubWorkerTask(void* /*param*/) {
  GitHubSnapshot snapshot;
  uint32_t lastAttemptMs = 0;
  uint32_t intervalMs = 0;
  bool clockStarted = false;
  for (;;) {
    const uint32_t now = millis();
    if (WiFi.status() != WL_CONNECTED) {
      if (snapshot.status != GitHubStatus::Offline) {
        snapshot.status = GitHubStatus::Offline;
        xQueueOverwrite(githubUpdates, &snapshot);
      }
    } else if (now - lastAttemptMs >= intervalMs) {
      if (!clockStarted) {
        Serial.println("[GitHub] Iniciando sincronizacao NTP...");
        configTime(0, 0, "pool.ntp.org", "time.google.com");
        clockStarted = true;
      }
      const uint32_t attemptStartMs = millis();
      snapshot.status = github.fetchProfile(snapshot.profile);
      lastAttemptMs = millis();
      intervalMs = kGitHubRetryIntervalMs;
      if (snapshot.status == GitHubStatus::Ok) {
        snapshot.hasProfile = true;
        intervalMs = kGitHubPollIntervalMs;
      } else if (snapshot.status == GitHubStatus::RateLimited) {
        intervalMs = github.retryIntervalMs();
      } else if (snapshot.status == GitHubStatus::Loading) {
        intervalMs = 5000;
      }
      Serial.printf("[GitHub] Status: %s (%lu ms) | proxima tentativa em %lu s\n",
                    githubStatusToString(snapshot.status),
                    static_cast<unsigned long>(lastAttemptMs - attemptStartMs),
                    static_cast<unsigned long>(intervalMs / 1000UL));
      xQueueOverwrite(githubUpdates, &snapshot);
    }
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}

String formatTimeMs(uint32_t timeMs) {
  const uint32_t totalSeconds = timeMs / 1000UL;
  const uint32_t minutes = totalSeconds / 60UL;
  const uint32_t seconds = totalSeconds % 60UL;

  char buffer[16];
  snprintf(buffer, sizeof(buffer), "%02lu:%02lu",
           static_cast<unsigned long>(minutes),
           static_cast<unsigned long>(seconds));
  return String(buffer);
}

void printSpotifyUpdate(SpotifyStatus status,
                        const SpotifyTrack& track,
                        int lastHttpCode) {
  Serial.println("----------------------------------------");
  Serial.printf("[Spotify] Status: %s (HTTP %d)\n",
                spotifyStatusToString(status),
                lastHttpCode);

  switch (status) {
    case SpotifyStatus::Ok:
      if (track.hasTrack) {
        Serial.printf("  Estado   : %s\n",
                      track.isPlaying ? "Tocando" : "Pausado");
        Serial.printf("  Musica   : %s\n", track.title.c_str());
        Serial.printf("  Artista  : %s\n", track.artist.c_str());
        Serial.printf("  Progresso: %s / %s\n",
                      formatTimeMs(track.progressMs).c_str(),
                      formatTimeMs(track.durationMs).c_str());
        Serial.printf("  Capa URL : %s\n",
                      track.albumArtUrl.isEmpty() ? "(indisponivel)" : "OK");
      } else {
        Serial.println(
            "  Sem faixa disponivel (ex.: anuncio ou item sem metadados).");
      }
      break;

    case SpotifyStatus::NoContent:
      Serial.println("  Nada tocando no momento.");
      break;

    case SpotifyStatus::RateLimited:
      Serial.printf(
          "  Rate limit ativo. Proxima tentativa em %lu s.\n",
          static_cast<unsigned long>(
              (spotify.getRateLimitRemainingMs() + 999UL) / 1000UL));
      break;

    case SpotifyStatus::AuthFailed:
      Serial.println("  Falha na autenticacao/renovacao do token OAuth2.");
      break;

    case SpotifyStatus::WifiDisconnected:
      Serial.println("  Wi-Fi desconectado.");
      break;

    case SpotifyStatus::NotConfigured:
      Serial.println("  Credenciais do Spotify nao configuradas.");
      break;

    case SpotifyStatus::HttpError:
      Serial.println("  Erro de rede ou resposta HTTP inesperada.");
      break;

    case SpotifyStatus::ParseError:
      Serial.println("  Erro ao fazer parse do JSON retornado pelo Spotify.");
      break;
  }
}

void publishTrackState(SpotifyStatus status,
                       const SpotifyTrack& track,
                       int lastHttpCode,
                       bool clearCover,
                       uint8_t* coverJpeg,
                       size_t coverJpegSize) {
  if (stateMutex == nullptr) {
    if (coverJpeg != nullptr) {
      free(coverJpeg);
    }
    return;
  }

  if (xSemaphoreTake(stateMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    sharedState.status = status;
    sharedState.track = track;
    sharedState.lastHttpCode = lastHttpCode;
    sharedState.hasTrackUpdate = true;

    if (clearCover) {
      if (sharedState.coverJpeg != nullptr) {
        free(sharedState.coverJpeg);
        sharedState.coverJpeg = nullptr;
        sharedState.coverJpegSize = 0;
      }
      sharedState.clearCover = true;
    }

    if (coverJpeg != nullptr && coverJpegSize > 0) {
      if (sharedState.coverJpeg != nullptr) {
        free(sharedState.coverJpeg);
      }
      sharedState.coverJpeg = coverJpeg;
      sharedState.coverJpegSize = coverJpegSize;
      sharedState.clearCover = false;
    }

    xSemaphoreGive(stateMutex);
  } else if (coverJpeg != nullptr) {
    free(coverJpeg);
  }
}

void spotifyWorkerTask(void* /*param*/) {
  bool wifiWasConnected = false;
  bool hasPolledOnce = false;
  uint32_t lastPollMs = 0;
  uint32_t lastWifiLogMs = millis();
  uint32_t lastWifiReconnectMs = lastWifiLogMs;
  String lastLoadedCoverUrl;

  for (;;) {
    const uint32_t nowMs = millis();
    const bool isConnected = (WiFi.status() == WL_CONNECTED);

    if (!isConnected) {
      if (wifiWasConnected) {
        wifiWasConnected = false;
        hasPolledOnce = false;
        lastLoadedCoverUrl = "";
        Serial.println("[Wi-Fi] Conexao perdida. Tentando reconectar...");
        SpotifyTrack emptyTrack;
        publishTrackState(SpotifyStatus::WifiDisconnected, emptyTrack, 0, true,
                          nullptr, 0);
        lastWifiReconnectMs = nowMs;
        WiFi.reconnect();
      } else {
        if (nowMs - lastWifiLogMs >= kWifiLogIntervalMs) {
          lastWifiLogMs = nowMs;
          Serial.println("[Wi-Fi] Conectando...");
        }
        if (nowMs - lastWifiReconnectMs >= kWifiReconnectIntervalMs) {
          lastWifiReconnectMs = nowMs;
          WiFi.disconnect();
          WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
        }
      }
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }

    if (!wifiWasConnected) {
      wifiWasConnected = true;
      Serial.println();
      Serial.printf("[Wi-Fi] Conectado! IP: %s | RSSI: %d dBm\n",
                    WiFi.localIP().toString().c_str(),
                    WiFi.RSSI());
    }

    if (!hasPolledOnce || (nowMs - lastPollMs >= kSpotifyPollIntervalMs)) {
      hasPolledOnce = true;
      lastPollMs = nowMs;

      SpotifyTrack track;
      const SpotifyStatus status = spotify.fetchCurrentlyPlaying(track);
      const int lastHttp = spotify.getLastHttpCode();

      uint8_t* coverJpeg = nullptr;
      size_t coverJpegSize = 0;
      bool clearCover = false;

      if (status == SpotifyStatus::Ok && track.hasTrack) {
        if (track.albumArtUrl.isEmpty()) {
          if (!lastLoadedCoverUrl.isEmpty()) {
            lastLoadedCoverUrl = "";
            clearCover = true;
          }
        } else if (track.albumArtUrl != lastLoadedCoverUrl) {
          Serial.println("[Spotify] Baixando capa do album...");
          if (spotify.downloadAlbumArtJpeg(
                  track.albumArtUrl, &coverJpeg, coverJpegSize,
                  display_config::kSpotifyMaxJpegBytes)) {
            lastLoadedCoverUrl = track.albumArtUrl;
            Serial.printf("[Spotify] Capa baixada (%u bytes).\n",
                          static_cast<unsigned>(coverJpegSize));
          } else {
            Serial.println("[Spotify] Falha ao baixar capa do album.");
          }
        }
      } else if (status == SpotifyStatus::NoContent ||
                 status == SpotifyStatus::AuthFailed) {
        if (!lastLoadedCoverUrl.isEmpty()) {
          lastLoadedCoverUrl = "";
        }
        clearCover = true;
      }

      publishTrackState(status, track, lastHttp, clearCover, coverJpeg,
                        coverJpegSize);
    }

    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);

  if (!display.begin()) {
    Serial.println("[Display] Falha ao inicializar CO5300/LVGL.");
  } else {
    lv_obj_t* spotifyTile = display.addHorizontalTile(0);
    if (!spotifyScreen.create(spotifyTile)) {
      Serial.println("[UI] Falha ao criar tela do Spotify.");
    } else {
      display.setActiveTile(spotifyTile, false);
    }
    githubScreen.create(display.addHorizontalTile(1));
  }

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  spotify.begin(SPOTIFY_CLIENT_ID, SPOTIFY_CLIENT_SECRET,
                SPOTIFY_REFRESH_TOKEN);

  stateMutex = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(spotifyWorkerTask, "spotify_worker",
                          kWorkerStackBytes, nullptr, 1, nullptr, 0);

  if (!github.isConfigured()) {
    githubScreen.update({GitHubStatus::NotConfigured});
  } else {
    githubUpdates = xQueueCreate(1, sizeof(GitHubSnapshot));
    if (githubUpdates == nullptr ||
        xTaskCreatePinnedToCore(githubWorkerTask, "github_worker",
                                kWorkerStackBytes, nullptr, 1, nullptr, 0) != pdPASS) {
      if (githubUpdates != nullptr) {
        vQueueDelete(githubUpdates);
        githubUpdates = nullptr;
      }
      githubScreen.update({GitHubStatus::RequestFailed});
    }
  }
}

void loop() {
  const uint32_t nowMs = millis();

  GitHubSnapshot githubSnapshot;
  if (githubUpdates != nullptr &&
      xQueueReceive(githubUpdates, &githubSnapshot, 0) == pdTRUE) {
    githubScreen.update(githubSnapshot);
  }

  bool hasTrackUpdate = false;
  SpotifyStatus status = SpotifyStatus::WifiDisconnected;
  SpotifyTrack track;
  int lastHttpCode = 0;
  bool clearCover = false;
  uint8_t* coverJpeg = nullptr;
  size_t coverJpegSize = 0;

  if (stateMutex != nullptr &&
      xSemaphoreTake(stateMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
    if (sharedState.hasTrackUpdate) {
      hasTrackUpdate = true;
      status = sharedState.status;
      track = sharedState.track;
      lastHttpCode = sharedState.lastHttpCode;
      sharedState.hasTrackUpdate = false;
    }
    if (sharedState.clearCover) {
      clearCover = true;
      sharedState.clearCover = false;
    }
    if (sharedState.coverJpeg != nullptr) {
      coverJpeg = sharedState.coverJpeg;
      coverJpegSize = sharedState.coverJpegSize;
      sharedState.coverJpeg = nullptr;
      sharedState.coverJpegSize = 0;
    }
    xSemaphoreGive(stateMutex);
  }

  if (clearCover) {
    spotifyScreen.clearCover();
  }

  if (coverJpeg != nullptr) {
    if (!spotifyScreen.setCoverJpeg(coverJpeg, coverJpegSize)) {
      Serial.println("[UI] Falha ao decodificar JPEG da capa.");
    }
    free(coverJpeg);
  }

  if (hasTrackUpdate) {
    spotifyScreen.update(status, track, nowMs);
    printSpotifyUpdate(status, track, lastHttpCode);
  }

  spotifyScreen.tick(nowMs);
  display.loop();
}
