#include "services/spotify_service.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <stdlib.h>

namespace {

constexpr const char* kTokenEndpoint = "https://accounts.spotify.com/api/token";
constexpr const char* kCurrentlyPlayingEndpoint =
    "https://api.spotify.com/v1/me/player/currently-playing";

constexpr uint16_t kHttpTimeoutMs = 10000;
constexpr uint16_t kConnectTimeoutMs = 8000;
constexpr uint32_t kTokenExpirySafetyMarginSec = 60;
constexpr uint32_t kDefaultRetryAfterSec = 10;
constexpr uint32_t kMaxRetryAfterSec = 300;

bool hasTimePassed(uint32_t nowMs, uint32_t targetMs) {
  return static_cast<int32_t>(nowMs - targetMs) >= 0;
}

}  // namespace

const char* spotifyStatusToString(SpotifyStatus status) {
  switch (status) {
    case SpotifyStatus::Ok:
      return "OK";
    case SpotifyStatus::NoContent:
      return "NO_CONTENT";
    case SpotifyStatus::WifiDisconnected:
      return "WIFI_DISCONNECTED";
    case SpotifyStatus::NotConfigured:
      return "NOT_CONFIGURED";
    case SpotifyStatus::AuthFailed:
      return "AUTH_FAILED";
    case SpotifyStatus::RateLimited:
      return "RATE_LIMITED";
    case SpotifyStatus::HttpError:
      return "HTTP_ERROR";
    case SpotifyStatus::ParseError:
      return "PARSE_ERROR";
    default:
      return "UNKNOWN";
  }
}

void SpotifyService::begin(const char* clientId,
                           const char* clientSecret,
                           const char* refreshToken) {
  _clientId = clientId ? clientId : "";
  _clientSecret = clientSecret ? clientSecret : "";
  _refreshToken = refreshToken ? refreshToken : "";
  _accessToken = "";
  _hasToken = false;
  _tokenExpiresAtMs = 0;
  _rateLimited = false;
  _rateLimitedUntilMs = 0;
  _lastHttpCode = 0;
}

bool SpotifyService::hasValidToken() const {
  if (!_hasToken || _accessToken.isEmpty()) {
    return false;
  }
  return !hasTimePassed(millis(), _tokenExpiresAtMs);
}

bool SpotifyService::isRateLimited() const {
  if (!_rateLimited) {
    return false;
  }
  return !hasTimePassed(millis(), _rateLimitedUntilMs);
}

uint32_t SpotifyService::getRateLimitRemainingMs() const {
  if (!isRateLimited()) {
    return 0;
  }
  return _rateLimitedUntilMs - millis();
}

bool SpotifyService::refreshAccessToken() {
  if (WiFi.status() != WL_CONNECTED) {
    _lastHttpCode = 0;
    return false;
  }

  if (_clientId.isEmpty() || _clientSecret.isEmpty() || _refreshToken.isEmpty()) {
    _lastHttpCode = 0;
    return false;
  }

  WiFiClientSecure client;
  client.setInsecure();  // Temporário para testes via Serial Monitor
  client.setTimeout(kHttpTimeoutMs / 1000);

  HTTPClient http;
  http.useHTTP10(true);
  http.setConnectTimeout(kConnectTimeoutMs);
  http.setTimeout(kHttpTimeoutMs);

  const char* headerKeys[] = {"Retry-After"};
  http.collectHeaders(headerKeys, 1);

  if (!http.begin(client, kTokenEndpoint)) {
    _lastHttpCode = -1;
    client.stop();
    return false;
  }

  const String basicAuth = base64Encode(_clientId + ":" + _clientSecret);
  http.addHeader("Authorization", "Basic " + basicAuth);
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  http.addHeader("Accept-Encoding", "identity");

  const String body =
      "grant_type=refresh_token&refresh_token=" + urlEncode(_refreshToken);

  const int httpCode = http.POST(body);
  _lastHttpCode = httpCode;

  bool refreshed = false;

  if (httpCode == HTTP_CODE_OK) {
    JsonDocument filter;
    filter["access_token"] = true;
    filter["expires_in"] = true;
    filter["refresh_token"] = true;

    JsonDocument doc;
    const DeserializationError err =
        deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));

    if (!err) {
      const char* token = doc["access_token"];
      if (token != nullptr && token[0] != '\0') {
        _accessToken = token;
        _hasToken = true;

        const uint32_t expiresInSec = doc["expires_in"] | 3600U;
        const uint32_t effectiveSec =
            (expiresInSec > kTokenExpirySafetyMarginSec)
                ? (expiresInSec - kTokenExpirySafetyMarginSec)
                : expiresInSec;
        _tokenExpiresAtMs = millis() + (effectiveSec * 1000UL);

        // Spotify pode opcionalmente rotacionar o refresh_token na resposta.
        const char* rotatedRefresh = doc["refresh_token"];
        if (rotatedRefresh != nullptr && rotatedRefresh[0] != '\0') {
          _refreshToken = rotatedRefresh;
        }

        refreshed = true;
      }
    }
    doc.clear();
  } else if (httpCode == 429) {
    uint32_t retrySec = kDefaultRetryAfterSec;
    if (http.hasHeader("Retry-After")) {
      const long parsed = http.header("Retry-After").toInt();
      if (parsed > 0) {
        retrySec = static_cast<uint32_t>(parsed);
      }
    }
    if (retrySec > kMaxRetryAfterSec) {
      retrySec = kMaxRetryAfterSec;
    }
    _rateLimited = true;
    _rateLimitedUntilMs = millis() + (retrySec * 1000UL);
    _accessToken = "";
    _hasToken = false;
  } else {
    _accessToken = "";
    _hasToken = false;
  }

  http.end();
  client.stop();
  return refreshed;
}

SpotifyStatus SpotifyService::fetchCurrentlyPlaying(SpotifyTrack& outTrack) {
  if (_clientId.isEmpty() || _clientSecret.isEmpty() || _refreshToken.isEmpty()) {
    return SpotifyStatus::NotConfigured;
  }

  if (WiFi.status() != WL_CONNECTED) {
    return SpotifyStatus::WifiDisconnected;
  }

  if (isRateLimited()) {
    return SpotifyStatus::RateLimited;
  }
  _rateLimited = false;

  if (!hasValidToken()) {
    if (!refreshAccessToken()) {
      return isRateLimited() ? SpotifyStatus::RateLimited
                             : SpotifyStatus::AuthFailed;
    }
  }

  return fetchCurrentlyPlayingInternal(outTrack, true);
}

SpotifyStatus SpotifyService::fetchCurrentlyPlayingInternal(
    SpotifyTrack& outTrack,
    bool allowRetryOn401) {
  int httpCode = 0;
  bool shouldRetry401 = false;
  SpotifyStatus result = SpotifyStatus::HttpError;

  // Escopo dedicado garante liberação dos buffers TLS antes de um eventual retry.
  {
    WiFiClientSecure client;
    client.setInsecure();  // Temporário para testes via Serial Monitor
    client.setTimeout(kHttpTimeoutMs / 1000);

    HTTPClient http;
    http.useHTTP10(true);
    http.setConnectTimeout(kConnectTimeoutMs);
    http.setTimeout(kHttpTimeoutMs);

    const char* headerKeys[] = {"Retry-After"};
    http.collectHeaders(headerKeys, 1);

    if (!http.begin(client, kCurrentlyPlayingEndpoint)) {
      _lastHttpCode = -1;
      client.stop();
      return SpotifyStatus::HttpError;
    }

    http.addHeader("Authorization", "Bearer " + _accessToken);
    http.addHeader("Accept-Encoding", "identity");

    httpCode = http.GET();
    _lastHttpCode = httpCode;

    if (httpCode == HTTP_CODE_OK) {
      if (parseTrackResponse(http.getStream(), outTrack)) {
        result = SpotifyStatus::Ok;
      } else {
        outTrack = SpotifyTrack{};
        result = SpotifyStatus::ParseError;
      }
    } else if (httpCode == HTTP_CODE_NO_CONTENT) {
      outTrack = SpotifyTrack{};
      outTrack.hasTrack = false;
      result = SpotifyStatus::NoContent;
    } else if (httpCode == HTTP_CODE_UNAUTHORIZED) {
      _accessToken = "";
      _hasToken = false;
      if (allowRetryOn401) {
        shouldRetry401 = true;
      } else {
        result = SpotifyStatus::AuthFailed;
      }
    } else if (httpCode == 429) {
      uint32_t retrySec = kDefaultRetryAfterSec;
      if (http.hasHeader("Retry-After")) {
        const long parsed = http.header("Retry-After").toInt();
        if (parsed > 0) {
          retrySec = static_cast<uint32_t>(parsed);
        }
      }
      if (retrySec > kMaxRetryAfterSec) {
        retrySec = kMaxRetryAfterSec;
      }
      _rateLimited = true;
      _rateLimitedUntilMs = millis() + (retrySec * 1000UL);
      result = SpotifyStatus::RateLimited;
    } else {
      result = SpotifyStatus::HttpError;
    }

    http.end();
    client.stop();
  }

  if (shouldRetry401) {
    if (!refreshAccessToken()) {
      return isRateLimited() ? SpotifyStatus::RateLimited
                             : SpotifyStatus::AuthFailed;
    }
    return fetchCurrentlyPlayingInternal(outTrack, false);
  }

  return result;
}

bool SpotifyService::parseTrackResponse(Stream& stream, SpotifyTrack& outTrack) {
  JsonDocument filter;
  filter["is_playing"] = true;
  filter["progress_ms"] = true;
  filter["item"]["name"] = true;
  filter["item"]["duration_ms"] = true;
  filter["item"]["artists"][0]["name"] = true;
  filter["item"]["album"]["images"][0]["url"] = true;
  filter["item"]["album"]["images"][0]["width"] = true;
  filter["item"]["album"]["images"][0]["height"] = true;

  JsonDocument doc;
  const DeserializationError err =
      deserializeJson(doc, stream, DeserializationOption::Filter(filter));

  if (err) {
    doc.clear();
    return false;
  }

  outTrack = SpotifyTrack{};
  outTrack.isPlaying = doc["is_playing"] | false;
  outTrack.progressMs = doc["progress_ms"] | 0U;

  const JsonVariantConst item = doc["item"];
  if (!item.isNull()) {
    const char* name = item["name"];
    const char* artist = item["artists"][0]["name"];
    outTrack.title = name ? name : "";
    outTrack.artist = artist ? artist : "";
    outTrack.durationMs = item["duration_ms"] | 0U;
    outTrack.hasTrack = !outTrack.title.isEmpty();

    const JsonArrayConst images = item["album"]["images"].as<JsonArrayConst>();
    if (!images.isNull()) {
      constexpr int kTargetCoverSize = 220;
      const char* bestUrl = nullptr;
      int bestSize = 0;

      for (const JsonVariantConst img : images) {
        const char* url = img["url"];
        if (url == nullptr || url[0] == '\0') {
          continue;
        }
        const int width = img["width"] | 0;
        if (bestUrl == nullptr) {
          bestUrl = url;
          bestSize = width;
          continue;
        }

        const bool bestMeetsTarget = bestSize >= kTargetCoverSize;
        const bool currMeetsTarget = width >= kTargetCoverSize;
        if (currMeetsTarget && (!bestMeetsTarget || width < bestSize)) {
          bestUrl = url;
          bestSize = width;
        } else if (!bestMeetsTarget && width > bestSize) {
          bestUrl = url;
          bestSize = width;
        }
      }

      if (bestUrl != nullptr) {
        outTrack.albumArtUrl = bestUrl;
      }
    }
  } else {
    outTrack.hasTrack = false;
  }

  doc.clear();
  return true;
}

bool SpotifyService::downloadAlbumArtJpeg(const String& url,
                                          uint8_t** outBuffer,
                                          size_t& outSize,
                                          size_t maxBytes) {
  if (outBuffer == nullptr || url.isEmpty() || maxBytes < 4) {
    return false;
  }
  *outBuffer = nullptr;
  outSize = 0;

  if (WiFi.status() != WL_CONNECTED) {
    return false;
  }

  WiFiClientSecure client;
  client.setInsecure();  // Temporário para testes
  client.setTimeout(8);

  HTTPClient http;
  http.useHTTP10(true);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setConnectTimeout(kConnectTimeoutMs);
  http.setTimeout(8000);

  if (!http.begin(client, url)) {
    client.stop();
    return false;
  }
  http.addHeader("Accept-Encoding", "identity");

  const int httpCode = http.GET();
  if (httpCode != HTTP_CODE_OK) {
    http.end();
    client.stop();
    return false;
  }

  const int contentLength = http.getSize();
  if (contentLength > 0 && static_cast<size_t>(contentLength) > maxBytes) {
    http.end();
    client.stop();
    return false;
  }

  const size_t allocSize =
      (contentLength > 0) ? static_cast<size_t>(contentLength) : maxBytes;
  uint8_t* buffer = static_cast<uint8_t*>(
      heap_caps_malloc(allocSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (buffer == nullptr) {
    buffer = static_cast<uint8_t*>(malloc(allocSize));
  }
  if (buffer == nullptr) {
    http.end();
    client.stop();
    return false;
  }

  WiFiClient* stream = http.getStreamPtr();
  size_t totalRead = 0;
  const uint32_t startMs = millis();
  constexpr uint32_t kReadTimeoutMs = 8000;

  while ((http.connected() || stream->available() > 0) &&
         (contentLength < 0 || totalRead < static_cast<size_t>(contentLength))) {
    const int avail = stream->available();
    if (avail > 0) {
      const size_t remaining = allocSize - totalRead;
      if (remaining == 0) {
        if (contentLength < 0) {
          // Excedeu limite máximo sem Content-Length conhecido
          totalRead = 0;
        }
        break;
      }
      const size_t toRead =
          (static_cast<size_t>(avail) < remaining) ? static_cast<size_t>(avail) : remaining;
      const int bytesRead = stream->readBytes(buffer + totalRead, toRead);
      if (bytesRead > 0) {
        totalRead += static_cast<size_t>(bytesRead);
      }
    } else if (!http.connected()) {
      break;
    } else {
      if (millis() - startMs > kReadTimeoutMs) {
        totalRead = 0;
        break;
      }
      yield();
    }
  }

  http.end();
  client.stop();

  const bool complete =
      (contentLength <= 0 || totalRead == static_cast<size_t>(contentLength));
  const bool validJpegHeader =
      (totalRead >= 4 && buffer[0] == 0xFF && buffer[1] == 0xD8);

  if (!complete || !validJpegHeader) {
    free(buffer);
    return false;
  }

  *outBuffer = buffer;
  outSize = totalRead;
  return true;
}

String SpotifyService::base64Encode(const String& input) {
  static constexpr char kAlphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

  const size_t len = input.length();
  String encoded;
  encoded.reserve(((len + 2) / 3) * 4);

  size_t i = 0;
  while (i < len) {
    const uint32_t octetA = static_cast<uint8_t>(input[i++]);
    const bool hasB = i < len;
    const uint32_t octetB = hasB ? static_cast<uint8_t>(input[i++]) : 0;
    const bool hasC = i < len;
    const uint32_t octetC = hasC ? static_cast<uint8_t>(input[i++]) : 0;

    const uint32_t triple = (octetA << 16) | (octetB << 8) | octetC;

    encoded += kAlphabet[(triple >> 18) & 0x3F];
    encoded += kAlphabet[(triple >> 12) & 0x3F];
    encoded += hasB ? kAlphabet[(triple >> 6) & 0x3F] : '=';
    encoded += hasC ? kAlphabet[triple & 0x3F] : '=';
  }

  return encoded;
}

String SpotifyService::urlEncode(const String& input) {
  static constexpr char kHex[] = "0123456789ABCDEF";

  String encoded;
  encoded.reserve(input.length());

  for (size_t i = 0; i < input.length(); ++i) {
    const unsigned char c = static_cast<unsigned char>(input[i]);
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
      encoded += static_cast<char>(c);
    } else {
      encoded += '%';
      encoded += kHex[(c >> 4) & 0x0F];
      encoded += kHex[c & 0x0F];
    }
  }

  return encoded;
}
