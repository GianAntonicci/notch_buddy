#include "services/antigravity_service.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <stdio.h>
#include <string.h>

namespace {

constexpr uint32_t kInitialRetryMs = 15000;
constexpr uint32_t kMaxRetryMs = 120000;
constexpr int kMaxResponseBytes = 16384;

}  // namespace

const char* antigravityStatusToString(AntigravityStatus status) {
  switch (status) {
    case AntigravityStatus::Loading:
      return "LOADING";
    case AntigravityStatus::Ok:
      return "OK";
    case AntigravityStatus::Offline:
      return "OFFLINE";
    case AntigravityStatus::NotConfigured:
      return "NOT_CONFIGURED";
    case AntigravityStatus::AuthFailed:
      return "AUTH_FAILED";
    case AntigravityStatus::CliMissing:
      return "CLI_MISSING";
    case AntigravityStatus::AccountAuthRequired:
      return "ACCOUNT_AUTH_REQUIRED";
    case AntigravityStatus::RequestFailed:
      return "REQUEST_FAILED";
  }
  return "UNKNOWN";
}

AntigravityService::AntigravityService(const AntigravityConfig& config)
    : _config(config) {}

bool AntigravityService::isConfigured() const {
  return _config.host != nullptr && _config.host[0] != '\0' &&
         _config.token != nullptr && _config.token[0] != '\0' &&
         _config.port > 0;
}

uint32_t AntigravityService::nextIntervalMs(AntigravityStatus lastStatus) const {
  if (lastStatus == AntigravityStatus::Ok) {
    return _config.pollIntervalMs;
  }
  if (lastStatus == AntigravityStatus::NotConfigured) {
    return kMaxRetryMs;
  }
  uint32_t backoff = kInitialRetryMs;
  const uint8_t shift = _consecutiveFailures > 3 ? 3 : _consecutiveFailures;
  backoff <<= shift;
  return backoff > kMaxRetryMs ? kMaxRetryMs : backoff;
}

AntigravityStatus AntigravityService::fetchUsage(
    AntigravityUsageData& outData) {
  if (!isConfigured()) {
    return AntigravityStatus::NotConfigured;
  }

  const uint32_t startMs = millis();
  char url[192];
  snprintf(url, sizeof(url), "https://%s:%u/api/antigravity/usage",
           _config.host, static_cast<unsigned>(_config.port));

  WiFiClientSecure client;
  if (_config.rootCaPem != nullptr && _config.rootCaPem[0] != '\0') {
    client.setCACert(_config.rootCaPem);
  } else {
    client.useBuiltinCACertBundle();
  }
  client.setHandshakeTimeout(15);
  client.setTimeout((_config.timeoutMs + 999) / 1000);

  HTTPClient http;
  http.useHTTP10(true);
  http.setReuse(false);
  http.setConnectTimeout(_config.timeoutMs);
  http.setTimeout(_config.timeoutMs);

  if (!http.begin(client, url)) {
    client.stop();
    ++_consecutiveFailures;
    return AntigravityStatus::RequestFailed;
  }

  http.setUserAgent("ESP32-Buddy");
  http.addHeader("Accept", "application/json");
  http.addHeader("Accept-Encoding", "identity");
  http.addHeader("Authorization", String("Bearer ") + _config.token);

  const int code = http.GET();
  const uint32_t elapsedMs = millis() - startMs;

  if (code == HTTP_CODE_UNAUTHORIZED || code == HTTP_CODE_FORBIDDEN) {
    Serial.printf(
        "[Antigravity] Falha de autenticacao local (HTTP %d) em %lu ms\n",
        code, static_cast<unsigned long>(elapsedMs));
    http.end();
    client.stop();
    ++_consecutiveFailures;
    return AntigravityStatus::AuthFailed;
  }

  if (code != HTTP_CODE_OK) {
    if (code < 0) {
      char tlsErr[128] = {};
      const int tlsCode = client.lastError(tlsErr, sizeof(tlsErr));
      Serial.printf(
          "[Antigravity] Erro HTTP %d (%s) em %lu ms | TLS err=%d (%s)\n",
          code, HTTPClient::errorToString(code).c_str(),
          static_cast<unsigned long>(elapsedMs), tlsCode,
          tlsErr[0] ? tlsErr : "nenhum");
    } else {
      Serial.printf("[Antigravity] HTTP %d em %lu ms\n", code,
                    static_cast<unsigned long>(elapsedMs));
    }
    http.end();
    client.stop();
    ++_consecutiveFailures;
    return AntigravityStatus::RequestFailed;
  }

  const int contentLen = http.getSize();
  if (contentLen > kMaxResponseBytes) {
    Serial.printf("[Antigravity] Resposta excede limite (%d bytes)\n",
                  contentLen);
    http.end();
    client.stop();
    ++_consecutiveFailures;
    return AntigravityStatus::RequestFailed;
  }

  const String payload = http.getString();
  http.end();
  client.stop();

  JsonDocument filter;
  filter["plan"] = true;
  filter["online"] = true;
  filter["status"] = true;
  filter["coding_active"] = true;
  filter["task_processing"] = true;
  filter["updated_at"] = true;
  filter["stale"] = true;
  filter["groups"][0]["id"] = true;
  filter["groups"][0]["name"] = true;
  filter["groups"][0]["models"] = true;
  filter["groups"][0]["limits"][0]["window_minutes"] = true;
  filter["groups"][0]["limits"][0]["remaining_percent"] = true;
  filter["groups"][0]["limits"][0]["reset_at"] = true;
  filter["tokens"] = true;

  JsonDocument doc;
  const DeserializationError err =
      deserializeJson(doc, payload, DeserializationOption::Filter(filter));
  if (err) {
    Serial.printf("[Antigravity] Erro parse JSON (%s) | len=%u em %lu ms\n",
                  err.c_str(), static_cast<unsigned>(payload.length()),
                  static_cast<unsigned long>(millis() - startMs));
    ++_consecutiveFailures;
    return AntigravityStatus::RequestFailed;
  }

  AntigravityUsageData parsed;
  strlcpy(parsed.plan, doc["plan"] | "", sizeof(parsed.plan));
  parsed.online = doc["online"] | false;
  parsed.stale = doc["stale"] | false;
  parsed.codingActive = doc["coding_active"] | false;
  parsed.taskProcessing = doc["task_processing"] | false;
  parsed.updatedAt = doc["updated_at"] | static_cast<int64_t>(0);

  const JsonArrayConst groupsArr = doc["groups"].as<JsonArrayConst>();
  if (!groupsArr.isNull()) {
    for (const JsonVariantConst gVar : groupsArr) {
      if (parsed.groupCount >= kMaxAntigravityGroups ||
          !gVar.is<JsonObjectConst>()) {
        break;
      }
      AntigravityGroup& g = parsed.groups[parsed.groupCount];
      strlcpy(g.id, gVar["id"] | "", sizeof(g.id));
      strlcpy(g.name, gVar["name"] | "", sizeof(g.name));
      if (g.name[0] == '\0') {
        continue;
      }

      // Join dynamic model names cleanly for details view.
      const JsonArrayConst modelsArr = gVar["models"].as<JsonArrayConst>();
      if (!modelsArr.isNull()) {
        size_t pos = 0;
        for (const JsonVariantConst mVar : modelsArr) {
          const char* m = mVar | "";
          if (m[0] == '\0') {
            continue;
          }
          if (pos > 0 && pos + 2 < sizeof(g.modelsSummary)) {
            g.modelsSummary[pos++] = ',';
            g.modelsSummary[pos++] = ' ';
          }
          const size_t avail = sizeof(g.modelsSummary) - pos;
          if (avail <= 1) {
            break;
          }
          const size_t copied = strlcpy(g.modelsSummary + pos, m, avail);
          pos += copied < avail ? copied : (avail - 1);
        }
      }

      const JsonArrayConst limsArr = gVar["limits"].as<JsonArrayConst>();
      if (!limsArr.isNull()) {
        for (const JsonVariantConst lVar : limsArr) {
          if (g.limitCount >= kMaxAntigravityLimits ||
              !lVar.is<JsonObjectConst>()) {
            break;
          }
          if (!lVar["remaining_percent"].is<int>()) {
            continue;
          }
          AntigravityLimit& lim = g.limits[g.limitCount++];
          lim.valid = true;
          lim.windowMinutes = lVar["window_minutes"] | 0U;
          lim.remainingPercent = static_cast<uint8_t>(
              constrain(lVar["remaining_percent"].as<int>(), 0, 100));
          lim.resetAt = lVar["reset_at"] | static_cast<int64_t>(0);
        }
      }

      ++parsed.groupCount;
    }
  }

  const JsonVariantConst tok = doc["tokens"];
  if (tok.is<JsonObjectConst>()) {
    parsed.tokensToday = tok["today"] | static_cast<uint64_t>(0);
    parsed.tokensWeek = tok["week"] | static_cast<uint64_t>(0);
    parsed.todayInput = tok["today_input"] | static_cast<uint64_t>(0);
    parsed.todayOutput = tok["today_output"] | static_cast<uint64_t>(0);
    parsed.todayCached = tok["today_cached"] | static_cast<uint64_t>(0);
    parsed.todayReasoning = tok["today_reasoning"] | static_cast<uint64_t>(0);
    parsed.weekInput = tok["week_input"] | static_cast<uint64_t>(0);
    parsed.weekOutput = tok["week_output"] | static_cast<uint64_t>(0);
    parsed.weekCached = tok["week_cached"] | static_cast<uint64_t>(0);
    parsed.weekReasoning = tok["week_reasoning"] | static_cast<uint64_t>(0);
    strlcpy(parsed.tokenScope, tok["scope"] | "local",
            sizeof(parsed.tokenScope));
  }

  outData = parsed;
  const char* serverStatus = doc["status"] | "ok";

  if (strcmp(serverStatus, "cli_missing") == 0) {
    ++_consecutiveFailures;
    return AntigravityStatus::CliMissing;
  }
  if (strcmp(serverStatus, "auth_required") == 0) {
    ++_consecutiveFailures;
    return AntigravityStatus::AccountAuthRequired;
  }
  if (!parsed.online) {
    ++_consecutiveFailures;
    return AntigravityStatus::RequestFailed;
  }

  _consecutiveFailures = 0;
  return AntigravityStatus::Ok;
}
