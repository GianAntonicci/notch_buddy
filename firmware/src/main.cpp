#include <Arduino.h>
#include <WiFi.h>

#include "secrets.h"
#include "services/spotify_service.h"

namespace {

constexpr uint32_t kSpotifyPollIntervalMs = 5000;
constexpr uint32_t kWifiLogIntervalMs = 2000;
constexpr uint32_t kWifiReconnectIntervalMs = 10000;

SpotifyService spotify;

bool wifiWasConnected = false;
bool hasPolledOnce = false;
uint32_t lastPollMs = 0;
uint32_t lastWifiLogMs = 0;
uint32_t lastWifiReconnectMs = 0;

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

void printSpotifyUpdate(SpotifyStatus status, const SpotifyTrack& track) {
  Serial.println("----------------------------------------");
  Serial.printf("[Spotify] Status: %s (HTTP %d)\n",
                spotifyStatusToString(status),
                spotify.getLastHttpCode());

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
      } else {
        Serial.println("  Sem faixa disponivel (ex.: anuncio ou item sem metadados).");
      }
      break;

    case SpotifyStatus::NoContent:
      Serial.println("  Nada tocando no momento.");
      break;

    case SpotifyStatus::RateLimited:
      Serial.printf("  Rate limit ativo. Proxima tentativa em %lu s.\n",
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

void handleWifiConnection(uint32_t nowMs) {
  const bool isConnected = (WiFi.status() == WL_CONNECTED);

  if (isConnected) {
    if (!wifiWasConnected) {
      wifiWasConnected = true;
      Serial.println();
      Serial.printf("[Wi-Fi] Conectado! IP: %s | RSSI: %d dBm\n",
                    WiFi.localIP().toString().c_str(),
                    WiFi.RSSI());
    }
    return;
  }

  if (wifiWasConnected) {
    wifiWasConnected = false;
    Serial.println("[Wi-Fi] Conexao perdida. Tentando reconectar...");
    lastWifiReconnectMs = nowMs;
    WiFi.reconnect();
    return;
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

}  // namespace

void setup() {
  Serial.begin(115200);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  spotify.begin(SPOTIFY_CLIENT_ID, SPOTIFY_CLIENT_SECRET, SPOTIFY_REFRESH_TOKEN);

  lastWifiLogMs = millis();
  lastWifiReconnectMs = lastWifiLogMs;
}

void loop() {
  const uint32_t nowMs = millis();
  handleWifiConnection(nowMs);

  if (WiFi.status() != WL_CONNECTED) {
    return;
  }

  if (!hasPolledOnce || (nowMs - lastPollMs >= kSpotifyPollIntervalMs)) {
    hasPolledOnce = true;
    lastPollMs = nowMs;

    SpotifyTrack track;
    const SpotifyStatus status = spotify.fetchCurrentlyPlaying(track);
    printSpotifyUpdate(status, track);
  }
}
