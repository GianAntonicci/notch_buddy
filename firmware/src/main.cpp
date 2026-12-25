#include <Arduino.h>
#include <WiFi.h>
#include <atomic>
#include <esp_sleep.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <stdlib.h>

#include "config/antigravity_config.h"
#include "config/chatgpt_config.h"
#include "config/display_config.h"
#include "config/user_config.h"
#include "display/display_manager.h"
#include "screens/antigravity_screen.h"
#include "screens/chatgpt_screen.h"
#include "screens/clock_screen.h"
#include "screens/face_screen.h"
#include "screens/github_screen.h"
#include "screens/spotify_screen.h"
#include "screens/weather_screen.h"
#include "secrets.h"
#include "services/antigravity_service.h"
#include "services/battery_service.h"
#include "services/chatgpt_service.h"
#include "services/spotify_service.h"
#include "services/weather_service.h"

namespace {

constexpr uint32_t kSpotifyPollIntervalMs = 5000;
constexpr uint32_t kAutoRotateIntervalMs = user_config::kAutoRotateIntervalMs;
constexpr uint32_t kWifiLogIntervalMs = 2000;
constexpr uint32_t kWifiReconnectIntervalMs = 10000;
constexpr uint32_t kWorkerStackBytes = 12288;
constexpr uint32_t kGitHubPollIntervalMs = 5 * 60 * 1000;
constexpr uint32_t kGitHubRetryIntervalMs = 60 * 1000;
constexpr uint32_t kGitHubInitialRetryIntervalMs = 10 * 1000;
constexpr uint32_t kWeatherPollIntervalMs = 10 * 60 * 1000;
constexpr uint32_t kWeatherRetryIntervalMs = 60 * 1000;
constexpr uint32_t kWeatherInitialRetryIntervalMs = 10 * 1000;
constexpr uint32_t kBatteryPollIntervalMs = 15 * 1000;
constexpr uint32_t kUsbCheckIntervalMs = 250;
constexpr double kSaoPauloLat = user_config::kWeatherLat;
constexpr double kSaoPauloLon = user_config::kWeatherLon;
constexpr long kGmtOffsetSec = user_config::kGmtOffsetSec;

DisplayManager display;
FaceScreen faceScreen;
SpotifyScreen spotifyScreen;
SpotifyService spotify;
GitHubScreen githubScreen;
GitHubService github(GITHUB_USERNAME, GITHUB_TOKEN);
ClockScreen clockScreen;
WeatherScreen weatherScreen;
WeatherService weather(kSaoPauloLat, kSaoPauloLon);
ChatGPTScreen chatgptScreen;
ChatGPTService chatgpt(chatgpt_config::getConfig());
AntigravityScreen antigravityScreen;
AntigravityService antigravity(antigravity_config::getConfig());
BatteryService battery;
QueueHandle_t githubUpdates = nullptr;
QueueHandle_t weatherUpdates = nullptr;
QueueHandle_t chatgptUpdates = nullptr;
QueueHandle_t antigravityUpdates = nullptr;

constexpr uint8_t kMaxAppTileCount = 6;
lv_obj_t* appTiles[kMaxAppTileCount] = {};
lv_obj_t* spotifyTile = nullptr;
std::atomic<bool> spotifyScreenActive{false};
std::atomic<bool> displayAsleep{false};
std::atomic<bool> onExternalPower{false};
uint8_t activeAppCount = 0;
uint32_t lastAutoRotateMs = 0;
uint32_t lastObservedTouchMs = 0;
uint32_t lastActivityMs = 0;
uint32_t lastBatteryPollMs = 0;
uint32_t lastUsbCheckMs = 0;
bool hasPolledBattery = false;
bool powerModeInitialized = false;
BatteryReading latestBatteryReading;

enum class DisplayPowerState : uint8_t {
  Active,
  Dimmed,
  Asleep,
};
DisplayPowerState displayPowerState = DisplayPowerState::Active;
ChatGPTSnapshot latestChatGPTState;
AntigravitySnapshot latestAntigravityState;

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

void updateSpotifyActiveState() {
  const bool active = (spotifyTile != nullptr) && !display.isFacesRowActive() &&
                      (display.getActiveTile() == spotifyTile);
  spotifyScreenActive.store(active, std::memory_order_relaxed);
}

void applyPowerMode(bool externalPower, uint32_t nowMs) {
  if (powerModeInitialized &&
      externalPower == onExternalPower.load(std::memory_order_relaxed)) {
    return;
  }

  powerModeInitialized = true;
  onExternalPower.store(externalPower, std::memory_order_relaxed);

  if (externalPower) {
    setCpuFrequencyMhz(240);
    WiFi.setSleep(WIFI_PS_NONE);
    if (displayPowerState == DisplayPowerState::Asleep) {
      display.wakeDisplay(user_config::kDisplayUsbBrightness);
      displayAsleep.store(false, std::memory_order_relaxed);
      lastObservedTouchMs = display.lastTouchMs();
      lastAutoRotateMs = nowMs;
    } else {
      display.setBrightness(user_config::kDisplayUsbBrightness);
    }
    displayPowerState = DisplayPowerState::Active;
    lastActivityMs = nowMs;
    Serial.println(
        "[Power] Cabo USB detectado: modo completo (240MHz, sem sleep).");
  } else {
    setCpuFrequencyMhz(160);
    WiFi.setSleep(WIFI_PS_MIN_MODEM);
    if (displayPowerState == DisplayPowerState::Active) {
      display.setBrightness(user_config::kDisplayBrightness);
    }
    lastActivityMs = nowMs;
    Serial.println(
        "[Power] Modo bateria ativo (160MHz, modem sleep, auto-dim/sleep).");
  }
}

void pollPowerState(uint32_t nowMs) {
  if (powerModeInitialized && (nowMs - lastUsbCheckMs >= kUsbCheckIntervalMs)) {
    lastUsbCheckMs = nowMs;
    battery.pollUsbConnected(nowMs);
    applyPowerMode(battery.isExternalPower(latestBatteryReading), nowMs);
  }

  if (hasPolledBattery && (nowMs - lastBatteryPollMs < kBatteryPollIntervalMs)) {
    return;
  }
  hasPolledBattery = true;
  lastBatteryPollMs = nowMs;
  lastUsbCheckMs = nowMs;

  battery.pollUsbConnected(nowMs);
  latestBatteryReading = battery.read();
  const bool externalPower = battery.isExternalPower(latestBatteryReading);
  applyPowerMode(externalPower, nowMs);

  if (user_config::kShowClock) {
    clockScreen.updateBattery(
        user_config::kShowBatteryHud && latestBatteryReading.hasBattery,
        latestBatteryReading.percent, latestBatteryReading.isLow);
  }

  if (latestBatteryReading.hasBattery) {
    Serial.printf("[Battery] %u mV (%u%%) [%s]%s\n",
                  static_cast<unsigned>(latestBatteryReading.voltageMv),
                  static_cast<unsigned>(latestBatteryReading.percent),
                  externalPower ? "USB" : "BAT",
                  latestBatteryReading.isLow ? " [LOW]" : "");
  }

  if (!externalPower && battery.shouldEnterDeepSleep()) {
    Serial.printf(
        "[Power] Bateria critica (%u mV). Entrando em deep sleep...\n",
        static_cast<unsigned>(latestBatteryReading.voltageMv));
    Serial.flush();
    displayAsleep.store(true, std::memory_order_relaxed);
    display.sleepDisplay();
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    if (display_config::kPinTouchInt >= 0) {
      esp_sleep_enable_ext0_wakeup(
          static_cast<gpio_num_t>(display_config::kPinTouchInt), 0);
    }
    esp_deep_sleep_start();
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

void networkWorkerTask(void* /*param*/) {
  bool wifiWasConnected = false;
  bool hasPolledSpotify = false;
  uint32_t lastSpotifyPollMs = 0;
  uint32_t lastWifiLogMs = millis();
  uint32_t lastWifiReconnectMs = lastWifiLogMs;
  String lastLoadedCoverUrl;

  const bool githubEnabled = (githubUpdates != nullptr);
  GitHubSnapshot githubSnapshot;
  bool hasPolledGitHub = false;
  uint32_t lastGitHubAttemptMs = 0;
  uint32_t githubIntervalMs = 0;

  const bool weatherEnabled = (weatherUpdates != nullptr);
  WeatherSnapshot weatherSnapshot;
  bool hasPolledWeather = false;
  uint32_t lastWeatherAttemptMs = 0;
  uint32_t weatherIntervalMs = 0;

  const bool chatgptEnabled = (chatgptUpdates != nullptr);
  ChatGPTSnapshot chatgptSnapshot;
  bool hasPolledChatGPT = false;
  uint32_t lastChatGPTAttemptMs = 0;
  uint32_t chatgptIntervalMs = 0;

  const bool antigravityEnabled = (antigravityUpdates != nullptr);
  AntigravitySnapshot antigravitySnapshot;
  bool hasPolledAntigravity = false;
  uint32_t lastAntigravityAttemptMs = 0;
  uint32_t antigravityIntervalMs = 0;
  bool ntpStarted = false;

  for (;;) {
    if (displayAsleep.load(std::memory_order_relaxed)) {
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }

    const uint32_t nowMs = millis();
    const bool isConnected = (WiFi.status() == WL_CONNECTED);

    if (!isConnected) {
      if (wifiWasConnected) {
        wifiWasConnected = false;
        hasPolledSpotify = false;
        lastLoadedCoverUrl = "";
        Serial.println("[Wi-Fi] Conexao perdida. Tentando reconectar...");
        SpotifyTrack emptyTrack;
        publishTrackState(SpotifyStatus::WifiDisconnected, emptyTrack, 0, true,
                          nullptr, 0);
        if (githubEnabled && githubSnapshot.status != GitHubStatus::Offline) {
          githubSnapshot.status = GitHubStatus::Offline;
          xQueueOverwrite(githubUpdates, &githubSnapshot);
        }
        if (weatherEnabled && weatherSnapshot.status != WeatherStatus::Offline) {
          weatherSnapshot.status = WeatherStatus::Offline;
          xQueueOverwrite(weatherUpdates, &weatherSnapshot);
        }
        if (chatgptEnabled && chatgptSnapshot.status != ChatGPTStatus::Offline) {
          chatgptSnapshot.status = ChatGPTStatus::Offline;
          xQueueOverwrite(chatgptUpdates, &chatgptSnapshot);
        }
        if (antigravityEnabled &&
            antigravitySnapshot.status != AntigravityStatus::Offline) {
          antigravitySnapshot.status = AntigravityStatus::Offline;
          xQueueOverwrite(antigravityUpdates, &antigravitySnapshot);
        }
        lastWifiReconnectMs = nowMs;
        WiFi.reconnect();
      } else {
        if (githubEnabled && githubSnapshot.status != GitHubStatus::Offline) {
          githubSnapshot.status = GitHubStatus::Offline;
          xQueueOverwrite(githubUpdates, &githubSnapshot);
        }
        if (weatherEnabled && weatherSnapshot.status != WeatherStatus::Offline) {
          weatherSnapshot.status = WeatherStatus::Offline;
          xQueueOverwrite(weatherUpdates, &weatherSnapshot);
        }
        if (chatgptEnabled && chatgptSnapshot.status != ChatGPTStatus::Offline) {
          chatgptSnapshot.status = ChatGPTStatus::Offline;
          xQueueOverwrite(chatgptUpdates, &chatgptSnapshot);
        }
        if (antigravityEnabled &&
            antigravitySnapshot.status != AntigravityStatus::Offline) {
          antigravitySnapshot.status = AntigravityStatus::Offline;
          xQueueOverwrite(antigravityUpdates, &antigravitySnapshot);
        }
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
      if (!ntpStarted) {
        Serial.println("[NTP] Iniciando sincronizacao NTP (UTC-3)...");
        configTime(kGmtOffsetSec, 0, "pool.ntp.org", "time.google.com");
        ntpStarted = true;
      }
      // Aguarda DNS/rota estabilizarem antes do primeiro handshake TLS.
      vTaskDelay(pdMS_TO_TICKS(500));
    }

    const bool allowSpotifyPoll =
        onExternalPower.load(std::memory_order_relaxed) ||
        spotifyScreenActive.load(std::memory_order_relaxed);
    if (user_config::kShowSpotify && allowSpotifyPoll &&
        (!hasPolledSpotify ||
         (nowMs - lastSpotifyPollMs >= kSpotifyPollIntervalMs))) {
      hasPolledSpotify = true;
      lastSpotifyPollMs = nowMs;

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

    if (githubEnabled &&
        (!hasPolledGitHub || (millis() - lastGitHubAttemptMs >= githubIntervalMs))) {
      hasPolledGitHub = true;
      const uint32_t attemptStartMs = millis();
      githubSnapshot.status = github.fetchProfile(githubSnapshot.profile);
      lastGitHubAttemptMs = millis();
      githubIntervalMs = githubSnapshot.hasProfile
                             ? kGitHubRetryIntervalMs
                             : kGitHubInitialRetryIntervalMs;
      if (githubSnapshot.status == GitHubStatus::Ok) {
        githubSnapshot.hasProfile = true;
        githubIntervalMs = kGitHubPollIntervalMs;
      } else if (githubSnapshot.status == GitHubStatus::RateLimited) {
        githubIntervalMs = github.retryIntervalMs();
      } else if (githubSnapshot.status == GitHubStatus::Loading) {
        githubIntervalMs = 2000;
      }
      Serial.printf("[GitHub] Status: %s (%lu ms) | proxima tentativa em %lu s\n",
                    githubStatusToString(githubSnapshot.status),
                    static_cast<unsigned long>(lastGitHubAttemptMs - attemptStartMs),
                    static_cast<unsigned long>(githubIntervalMs / 1000UL));
      xQueueOverwrite(githubUpdates, &githubSnapshot);
    }

    if (weatherEnabled &&
        (!hasPolledWeather ||
         (millis() - lastWeatherAttemptMs >= weatherIntervalMs))) {
      hasPolledWeather = true;
      const uint32_t attemptStartMs = millis();
      weatherSnapshot.status = weather.fetchCurrent(weatherSnapshot.data);
      lastWeatherAttemptMs = millis();
      if (weatherSnapshot.status == WeatherStatus::Ok) {
        weatherSnapshot.hasData = true;
        weatherIntervalMs = kWeatherPollIntervalMs;
      } else {
        weatherIntervalMs = weatherSnapshot.hasData
                                ? kWeatherRetryIntervalMs
                                : kWeatherInitialRetryIntervalMs;
      }
      Serial.printf(
          "[Weather] Status: %s (%lu ms) | proxima tentativa em %lu s\n",
          weatherStatusToString(weatherSnapshot.status),
          static_cast<unsigned long>(lastWeatherAttemptMs - attemptStartMs),
          static_cast<unsigned long>(weatherIntervalMs / 1000UL));
      xQueueOverwrite(weatherUpdates, &weatherSnapshot);
    }

    if (chatgptEnabled &&
        (!hasPolledChatGPT ||
         (millis() - lastChatGPTAttemptMs >= chatgptIntervalMs))) {
      hasPolledChatGPT = true;
      const uint32_t attemptStartMs = millis();
      ChatGPTUsageData fetched;
      chatgptSnapshot.status = chatgpt.fetchUsage(fetched);
      lastChatGPTAttemptMs = millis();
      if (chatgptSnapshot.status == ChatGPTStatus::Ok ||
          fetched.updatedAt > 0 || fetched.hasFiveHour || fetched.hasWeekly) {
        chatgptSnapshot.data = fetched;
        chatgptSnapshot.hasData = true;
      }
      chatgptIntervalMs = chatgpt.nextIntervalMs(chatgptSnapshot.status);
      Serial.printf(
          "[ChatGPT] Status: %s (%lu ms) | proxima tentativa em %lu s\n",
          chatgptStatusToString(chatgptSnapshot.status),
          static_cast<unsigned long>(lastChatGPTAttemptMs - attemptStartMs),
          static_cast<unsigned long>(chatgptIntervalMs / 1000UL));
      xQueueOverwrite(chatgptUpdates, &chatgptSnapshot);
    }

    if (antigravityEnabled &&
        (!hasPolledAntigravity ||
         (millis() - lastAntigravityAttemptMs >= antigravityIntervalMs))) {
      hasPolledAntigravity = true;
      const uint32_t attemptStartMs = millis();
      AntigravityUsageData fetched;
      antigravitySnapshot.status = antigravity.fetchUsage(fetched);
      lastAntigravityAttemptMs = millis();
      if (antigravitySnapshot.status == AntigravityStatus::Ok ||
          fetched.updatedAt > 0 || fetched.groupCount > 0) {
        antigravitySnapshot.data = fetched;
        antigravitySnapshot.hasData = true;
      }
      antigravityIntervalMs =
          antigravity.nextIntervalMs(antigravitySnapshot.status);
      Serial.printf(
          "[Antigravity] Status: %s (%lu ms) | proxima tentativa em %lu s\n",
          antigravityStatusToString(antigravitySnapshot.status),
          static_cast<unsigned long>(lastAntigravityAttemptMs - attemptStartMs),
          static_cast<unsigned long>(antigravityIntervalMs / 1000UL));
      xQueueOverwrite(antigravityUpdates, &antigravitySnapshot);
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
    display.setBrightness(user_config::kDisplayBrightness);

    if (user_config::kShowFace) {
      if (!faceScreen.create(display)) {
        Serial.println("[UI] Falha ao criar telas de rostos.");
      }
    }

    activeAppCount = 0;
    if (user_config::kShowSpotify) {
      spotifyTile = display.addHorizontalTile(activeAppCount);
      appTiles[activeAppCount] = spotifyTile;
      if (!spotifyScreen.create(spotifyTile)) {
        Serial.println("[UI] Falha ao criar tela do Spotify.");
      }
      ++activeAppCount;
    }
    if (user_config::kShowGitHub) {
      appTiles[activeAppCount] = display.addHorizontalTile(activeAppCount);
      githubScreen.create(appTiles[activeAppCount]);
      ++activeAppCount;
    }
    if (user_config::kShowClock) {
      appTiles[activeAppCount] = display.addHorizontalTile(activeAppCount);
      clockScreen.create(appTiles[activeAppCount]);
      ++activeAppCount;
    }
    if (user_config::kShowWeather) {
      appTiles[activeAppCount] = display.addHorizontalTile(activeAppCount);
      weatherScreen.create(appTiles[activeAppCount]);
      ++activeAppCount;
    }
    if (user_config::kShowChatGPT) {
      appTiles[activeAppCount] = display.addHorizontalTile(activeAppCount);
      chatgptScreen.create(appTiles[activeAppCount]);
      ++activeAppCount;
    }
    if (user_config::kShowAntigravity) {
      appTiles[activeAppCount] = display.addHorizontalTile(activeAppCount);
      antigravityScreen.create(appTiles[activeAppCount]);
      ++activeAppCount;
    }

    if (activeAppCount > 0) {
      display.setActiveTile(appTiles[0], false);
    }
    if (user_config::kShowFace) {
      display.showFacesRow(false);
    } else if (activeAppCount > 0) {
      display.showAppsRow(false);
    }
    updateSpotifyActiveState();
    lastObservedTouchMs = display.lastTouchMs();
    lastActivityMs = millis();
    lastAutoRotateMs = lastActivityMs;
  }

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);

  battery.begin(user_config::kBatteryAdcPin, user_config::kBatteryDividerRatio,
                user_config::kBatteryLowSleepMv);
  pollPowerState(millis());

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  if (user_config::kShowSpotify) {
    spotify.begin(SPOTIFY_CLIENT_ID, SPOTIFY_CLIENT_SECRET,
                  SPOTIFY_REFRESH_TOKEN);
  }

  if (user_config::kShowGitHub) {
    if (!github.isConfigured()) {
      githubScreen.update({GitHubStatus::NotConfigured});
    } else {
      githubUpdates = xQueueCreate(1, sizeof(GitHubSnapshot));
      if (githubUpdates == nullptr) {
        githubScreen.update({GitHubStatus::RequestFailed});
      }
    }
  }

  if (user_config::kShowWeather) {
    weatherUpdates = xQueueCreate(1, sizeof(WeatherSnapshot));
    if (weatherUpdates == nullptr) {
      weatherScreen.update({WeatherStatus::RequestFailed});
    }
  }

  if (user_config::kShowChatGPT) {
    if (!chatgpt.isConfigured()) {
      chatgptScreen.update({ChatGPTStatus::NotConfigured});
    } else {
      chatgptUpdates = xQueueCreate(1, sizeof(ChatGPTSnapshot));
      if (chatgptUpdates == nullptr) {
        chatgptScreen.update({ChatGPTStatus::RequestFailed});
      }
    }
  }

  if (user_config::kShowAntigravity) {
    if (!antigravity.isConfigured()) {
      antigravityScreen.update({AntigravityStatus::NotConfigured});
    } else {
      antigravityUpdates = xQueueCreate(1, sizeof(AntigravitySnapshot));
      if (antigravityUpdates == nullptr) {
        antigravityScreen.update({AntigravityStatus::RequestFailed});
      }
    }
  }

  stateMutex = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(networkWorkerTask, "network_worker",
                          kWorkerStackBytes, nullptr, 1, nullptr, 0);
}

void loop() {
  const uint32_t nowMs = millis();
  pollPowerState(nowMs);

  if (displayPowerState == DisplayPowerState::Asleep) {
    if (display.checkTouchWake()) {
      const uint8_t targetBrightness =
          onExternalPower.load(std::memory_order_relaxed)
              ? user_config::kDisplayUsbBrightness
              : user_config::kDisplayBrightness;
      display.wakeDisplay(targetBrightness);
      displayPowerState = DisplayPowerState::Active;
      displayAsleep.store(false, std::memory_order_relaxed);
      lastObservedTouchMs = display.lastTouchMs();
      lastActivityMs = millis();
      lastAutoRotateMs = lastActivityMs;
      Serial.println("[Power] Display acordado por toque.");
      return;
    } else {
      vTaskDelay(pdMS_TO_TICKS(50));
      return;
    }
  }

  GitHubSnapshot githubSnapshot;
  if (githubUpdates != nullptr &&
      xQueueReceive(githubUpdates, &githubSnapshot, 0) == pdTRUE) {
    githubScreen.update(githubSnapshot);
  }

  WeatherSnapshot weatherSnapshot;
  if (weatherUpdates != nullptr &&
      xQueueReceive(weatherUpdates, &weatherSnapshot, 0) == pdTRUE) {
    weatherScreen.update(weatherSnapshot);
  }

  ChatGPTSnapshot chatgptSnapshot;
  if (chatgptUpdates != nullptr &&
      xQueueReceive(chatgptUpdates, &chatgptSnapshot, 0) == pdTRUE) {
    latestChatGPTState = chatgptSnapshot;
    chatgptScreen.update(chatgptSnapshot);
  }

  AntigravitySnapshot antigravitySnapshot;
  if (antigravityUpdates != nullptr &&
      xQueueReceive(antigravityUpdates, &antigravitySnapshot, 0) == pdTRUE) {
    latestAntigravityState = antigravitySnapshot;
    antigravityScreen.update(antigravitySnapshot);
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

  const uint32_t touchMs = display.lastTouchMs();
  if (touchMs != lastObservedTouchMs) {
    lastObservedTouchMs = touchMs;
    lastActivityMs = nowMs;
    lastAutoRotateMs = nowMs;
    if (displayPowerState == DisplayPowerState::Dimmed) {
      const uint8_t targetBrightness =
          onExternalPower.load(std::memory_order_relaxed)
              ? user_config::kDisplayUsbBrightness
              : user_config::kDisplayBrightness;
      display.setBrightness(targetBrightness);
      displayPowerState = DisplayPowerState::Active;
    }
  } else if (!onExternalPower.load(std::memory_order_relaxed)) {
    const uint32_t idleMs =
        (nowMs >= lastActivityMs) ? (nowMs - lastActivityMs) : 0;
    if (user_config::kDisplaySleepTimeoutMs > 0 &&
        idleMs >= user_config::kDisplaySleepTimeoutMs) {
      display.sleepDisplay();
      displayPowerState = DisplayPowerState::Asleep;
      displayAsleep.store(true, std::memory_order_relaxed);
      Serial.println("[Power] Display em sleep por inatividade.");
      return;
    }
    if (displayPowerState == DisplayPowerState::Active &&
        user_config::kDisplayDimTimeoutMs > 0 &&
        idleMs >= user_config::kDisplayDimTimeoutMs) {
      display.setBrightness(user_config::kDisplayDimBrightness);
      displayPowerState = DisplayPowerState::Dimmed;
    }
  }

  if (kAutoRotateIntervalMs > 0 &&
      (nowMs - lastAutoRotateMs >= kAutoRotateIntervalMs)) {
    lastAutoRotateMs = nowMs;
    if (display.isFacesRowActive()) {
      if (activeAppCount > 0) {
        display.setActiveTile(appTiles[0], false);
        display.showAppsRow(false);
      } else if (user_config::kShowFace) {
        faceScreen.selectDifferentExpression(false);
      }
    } else if (activeAppCount > 0) {
      lv_obj_t* currentApp = display.getActiveTile();
      int nextIdx = -1;
      for (int i = 0; i < activeAppCount; ++i) {
        if (appTiles[i] == currentApp) {
          nextIdx = i + 1;
          break;
        }
      }
      if (nextIdx >= 0 && nextIdx < activeAppCount) {
        display.setActiveTile(appTiles[nextIdx], false);
      } else if (user_config::kShowFace) {
        bool agLowLimit = false;
        if (latestAntigravityState.hasData) {
          for (uint8_t gi = 0; gi < latestAntigravityState.data.groupCount;
               ++gi) {
            const AntigravityGroup& g = latestAntigravityState.data.groups[gi];
            for (uint8_t li = 0; li < g.limitCount; ++li) {
              if (g.limits[li].valid && g.limits[li].remainingPercent < 10) {
                agLowLimit = true;
              }
            }
          }
        }
        const bool lowLimit =
            agLowLimit ||
            (latestChatGPTState.hasData &&
             ((latestChatGPTState.data.hasFiveHour &&
               latestChatGPTState.data.fiveHourRemaining < 10) ||
              (latestChatGPTState.data.hasWeekly &&
               latestChatGPTState.data.weeklyRemaining < 10)));
        if (lowLimit) {
          faceScreen.setExpression(ExpressionType::Scared, false);
        } else if ((latestAntigravityState.hasData &&
                    (latestAntigravityState.data.taskProcessing ||
                     latestAntigravityState.data.codingActive)) ||
                   (latestChatGPTState.hasData &&
                    latestChatGPTState.data.codingActive)) {
          faceScreen.setExpression(ExpressionType::Thinking, false);
        } else {
          faceScreen.selectDifferentExpression(false);
        }
        display.showFacesRow(false);
      } else {
        display.setActiveTile(appTiles[0], false);
      }
    }
  }

  if (user_config::kShowFace) {
    faceScreen.tick(nowMs);
  }
  if (user_config::kShowSpotify) {
    spotifyScreen.tick(nowMs);
  }
  if (user_config::kShowClock) {
    clockScreen.tick(nowMs);
  }
  if (user_config::kShowChatGPT) {
    chatgptScreen.tick(nowMs);
  }
  if (user_config::kShowAntigravity) {
    antigravityScreen.tick(nowMs);
  }
  display.loop();
  updateSpotifyActiveState();
  if (!onExternalPower.load(std::memory_order_relaxed)) {
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}
