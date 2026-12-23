#include "services/chatgpt_service.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <stdio.h>
#include <string.h>

namespace {

constexpr uint32_t kInitialRetryMs = 15000;
constexpr uint32_t kMaxRetryMs = 120000;

}  // namespace

const char* chatgptStatusToString(ChatGPTStatus status) {
  switch (status) {
    case ChatGPTStatus::Loading:
      return "LOADING";
    case ChatGPTStatus::Ok:
      return "OK";
    case ChatGPTStatus::Offline:
      return "OFFLINE";
    case ChatGPTStatus::NotConfigured:
      return "NOT_CONFIGURED";
    case ChatGPTStatus::AuthFailed:
      return "AUTH_FAILED";
    case ChatGPTStatus::CodexMissing:
      return "CODEX_MISSING";
    case ChatGPTStatus::CodexAuthRequired:
      return "CODEX_AUTH_REQUIRED";
    case ChatGPTStatus::RequestFailed:
      return "REQUEST_FAILED";
  }
  return "UNKNOWN";
}

ChatGPTService::ChatGPTService(const ChatGPTConfig& config) : _config(config) {}

bool ChatGPTService::isConfigured() const {
  return _config.host != nullptr && _config.host[0] != '\0' &&
         _config.token != nullptr && _config.token[0] != '\0' &&
         _config.port > 0;
}

uint32_t ChatGPTService::nextIntervalMs(ChatGPTStatus lastStatus) const {
  if (lastStatus == ChatGPTStatus::Ok) {
    return _config.pollIntervalMs;
  }
  if (lastStatus == ChatGPTStatus::NotConfigured) {
    return kMaxRetryMs;
  }
  uint32_t backoff = kInitialRetryMs;
  const uint8_t shift = _consecutiveFailures > 3 ? 3 : _consecutiveFailures;
  backoff <<= shift;
  return backoff > kMaxRetryMs ? kMaxRetryMs : backoff;
}

ChatGPTStatus ChatGPTService::fetchUsage(ChatGPTUsageData& outData) {
  if (!isConfigured()) {
    return ChatGPTStatus::NotConfigured;
  }

  const uint32_t startMs = millis();
  char url[192];
  snprintf(url, sizeof(url), "https://%s:%u/api/chatgpt/usage", _config.host,
           static_cast<unsigned>(_config.port));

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
    return ChatGPTStatus::RequestFailed;
  }

  http.setUserAgent("ESP32-Buddy");
  http.addHeader("Accept", "application/json");
  http.addHeader("Accept-Encoding", "identity");
  http.addHeader("Authorization", String("Bearer ") + _config.token);

  const int code = http.GET();
  const uint32_t elapsedMs = millis() - startMs;

  if (code == HTTP_CODE_UNAUTHORIZED || code == HTTP_CODE_FORBIDDEN) {
    Serial.printf("[ChatGPT] Falha de autenticacao local (HTTP %d) em %lu ms\n",
                  code, static_cast<unsigned long>(elapsedMs));
    http.end();
    client.stop();
    ++_consecutiveFailures;
    return ChatGPTStatus::AuthFailed;
  }

  if (code != HTTP_CODE_OK) {
    if (code < 0) {
      char tlsErr[128] = {};
      const int tlsCode = client.lastError(tlsErr, sizeof(tlsErr));
      Serial.printf(
          "[ChatGPT] Erro HTTP %d (%s) em %lu ms | TLS err=%d (%s)\n", code,
          HTTPClient::errorToString(code).c_str(),
          static_cast<unsigned long>(elapsedMs), tlsCode,
          tlsErr[0] ? tlsErr : "nenhum");
    } else {
      Serial.printf("[ChatGPT] HTTP %d em %lu ms\n", code,
                    static_cast<unsigned long>(elapsedMs));
    }
    http.end();
    client.stop();
    ++_consecutiveFailures;
    return ChatGPTStatus::RequestFailed;
  }

  const String payload = http.getString();
  http.end();
  client.stop();

  JsonDocument filter;
  filter["plan"] = true;
  filter["online"] = true;
  filter["status"] = true;
  filter["limit_scope"] = true;
  filter["coding_active"] = true;
  filter["updated_at"] = true;
  filter["stale"] = true;
  filter["limits"]["five_hour"] = true;
  filter["limits"]["weekly"] = true;
  filter["tokens"] = true;

  JsonDocument doc;
  const DeserializationError err =
      deserializeJson(doc, payload, DeserializationOption::Filter(filter));

  if (err) {
    Serial.printf("[ChatGPT] Erro parse JSON (%s) | len=%u em %lu ms\n",
                  err.c_str(), static_cast<unsigned>(payload.length()),
                  static_cast<unsigned long>(millis() - startMs));
    ++_consecutiveFailures;
    return ChatGPTStatus::RequestFailed;
  }

  ChatGPTUsageData parsed;
  const char* plan = doc["plan"] | "";
  strlcpy(parsed.plan, plan, sizeof(parsed.plan));

  const char* limitScope = doc["limit_scope"] | "";
  strlcpy(parsed.limitScope, limitScope, sizeof(parsed.limitScope));

  parsed.online = doc["online"] | false;
  parsed.stale = doc["stale"] | false;
  parsed.codingActive = doc["coding_active"] | false;
  parsed.updatedAt = doc["updated_at"] | static_cast<int64_t>(0);

  const JsonVariantConst fh = doc["limits"]["five_hour"];
  if (fh.is<JsonObjectConst>() && fh["remaining_percent"].is<int>()) {
    parsed.hasFiveHour = true;
    const int rem = fh["remaining_percent"].as<int>();
    parsed.fiveHourRemaining = static_cast<uint8_t>(constrain(rem, 0, 100));
    parsed.fiveHourResetAt = fh["reset_at"] | static_cast<int64_t>(0);
    parsed.fiveHourWindowMins = fh["window_minutes"] | 0U;
  }

  const JsonVariantConst wk = doc["limits"]["weekly"];
  if (wk.is<JsonObjectConst>() && wk["remaining_percent"].is<int>()) {
    parsed.hasWeekly = true;
    const int rem = wk["remaining_percent"].as<int>();
    parsed.weeklyRemaining = static_cast<uint8_t>(constrain(rem, 0, 100));
    parsed.weeklyResetAt = wk["reset_at"] | static_cast<int64_t>(0);
    parsed.weeklyWindowMins = wk["window_minutes"] | 0U;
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
    const char* scope = tok["scope"] | "local";
    strlcpy(parsed.tokenScope, scope, sizeof(parsed.tokenScope));
  }

  outData = parsed;
  const char* serverStatus = doc["status"] | "ok";

  if (strcmp(serverStatus, "codex_missing") == 0) {
    ++_consecutiveFailures;
    return ChatGPTStatus::CodexMissing;
  }
  if (strcmp(serverStatus, "auth_required") == 0 ||
      strcmp(serverStatus, "non_chatgpt_auth") == 0) {
    ++_consecutiveFailures;
    return ChatGPTStatus::CodexAuthRequired;
  }
  if (!parsed.online) {
    ++_consecutiveFailures;
    return ChatGPTStatus::RequestFailed;
  }

  _consecutiveFailures = 0;
  return ChatGPTStatus::Ok;
}
