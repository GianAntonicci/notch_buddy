#include "services/github_service.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <time.h>

namespace {

constexpr char kApiHost[] = "https://api.github.com";
constexpr time_t kFirstValidTime = 1704067200;  // 2024-01-01 UTC
constexpr time_t kCommitPeriodSeconds = 30 * 24 * 60 * 60;

bool validLogin(const char* login) {
  const size_t length = strlen(login);
  return length > 0 && length < sizeof(GitHubProfile::login) &&
         strspn(login, "abcdefghijklmnopqrstuvwxyz"
                       "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") == length;
}

GitHubStatus getJson(const String& path, const char* token,
                     const JsonDocument& filter, JsonDocument& json,
                     uint32_t& retryMs) {
  const uint32_t startMs = millis();
  Serial.printf("[GitHub] GET %s (heap=%lu, internal=%lu)\n",
                path.c_str(),
                static_cast<unsigned long>(ESP.getFreeHeap()),
                static_cast<unsigned long>(
                    heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));

  WiFiClientSecure client;
  client.useBuiltinCACertBundle();
  client.setHandshakeTimeout(15);
  client.setTimeout(12);

  HTTPClient http;
  http.useHTTP10(true);
  http.setReuse(false);
  http.setConnectTimeout(10000);
  http.setTimeout(12000);
  if (!http.begin(client, String(kApiHost) + path)) {
    Serial.printf("[GitHub] http.begin() falhou para %s (%lu ms)\n",
                  path.c_str(), static_cast<unsigned long>(millis() - startMs));
    client.stop();
    return GitHubStatus::RequestFailed;
  }

  const char* headers[] = {"Retry-After", "X-RateLimit-Remaining",
                           "X-RateLimit-Reset"};
  http.collectHeaders(headers, 3);
  http.setUserAgent("ESP32-Buddy");
  http.addHeader("Accept", "application/vnd.github+json");
  http.addHeader("Accept-Encoding", "identity");
  http.addHeader("X-GitHub-Api-Version", "2022-11-28");
  if (*token) {
    http.addHeader("Authorization", String("Bearer ") + token);
  }

  const int code = http.GET();
  const uint32_t elapsedMs = millis() - startMs;
  GitHubStatus result = GitHubStatus::RequestFailed;

  if (code == HTTP_CODE_OK) {
    const int expectedSize = http.getSize();
    const String payload = http.getString();
    http.end();
    client.stop();

    const DeserializationError err = deserializeJson(
        json, payload, DeserializationOption::Filter(filter));
    const uint32_t totalMs = millis() - startMs;
    if (err) {
      Serial.printf(
          "[GitHub] HTTP 200 mas erro no JSON (%s) | len=%u expected=%d em %lu ms\n",
          err.c_str(), static_cast<unsigned>(payload.length()), expectedSize,
          static_cast<unsigned long>(totalMs));
      return GitHubStatus::RequestFailed;
    }
    Serial.printf("[GitHub] HTTP 200 OK (%u bytes) em %lu ms\n",
                  static_cast<unsigned>(payload.length()),
                  static_cast<unsigned long>(totalMs));
    return GitHubStatus::Ok;
  } else if (code < 0) {
    char tlsErr[128] = {};
    const int tlsCode = client.lastError(tlsErr, sizeof(tlsErr));
    Serial.printf(
        "[GitHub] Erro HTTP %d (%s) em %lu ms | TLS err=%d (%s)\n",
        code, HTTPClient::errorToString(code).c_str(),
        static_cast<unsigned long>(elapsedMs), tlsCode,
        tlsErr[0] ? tlsErr : "nenhum");
    result = GitHubStatus::RequestFailed;
  } else {
    Serial.printf(
        "[GitHub] HTTP %d em %lu ms | RateLimit-Remaining=%s | Retry-After=%s\n",
        code, static_cast<unsigned long>(elapsedMs),
        http.hasHeader("X-RateLimit-Remaining")
            ? http.header("X-RateLimit-Remaining").c_str()
            : "-",
        http.hasHeader("Retry-After") ? http.header("Retry-After").c_str() : "-");

    if (code == 429 || (code == HTTP_CODE_FORBIDDEN &&
                        (http.hasHeader("Retry-After") ||
                         http.header("X-RateLimit-Remaining") == "0"))) {
      long seconds = http.header("Retry-After").toInt();
      if (http.header("X-RateLimit-Remaining") == "0") {
        const long reset = http.header("X-RateLimit-Reset").toInt();
        const long untilReset = reset - static_cast<long>(time(nullptr));
        seconds = max(seconds, untilReset + 1);
      }
      retryMs = static_cast<uint32_t>(constrain(seconds, 60L, 86400L)) * 1000;
      result = GitHubStatus::RateLimited;
    } else if (code == HTTP_CODE_UNAUTHORIZED || code == HTTP_CODE_FORBIDDEN) {
      result = GitHubStatus::AuthFailed;
    } else {
      result = code == HTTP_CODE_NOT_FOUND ? GitHubStatus::ProfileNotFound
                                           : GitHubStatus::RequestFailed;
    }
  }

  http.end();
  client.stop();
  return result;
}

GitHubStatus getCount(const String& query, const char* token,
                      uint32_t& retryMs, uint32_t& count, bool& incomplete) {
  JsonDocument filter;
  filter["total_count"] = true;
  filter["incomplete_results"] = true;
  JsonDocument json;
  const auto status = getJson(query, token, filter, json, retryMs);
  if (status != GitHubStatus::Ok) {
    return status;
  }
  if (!json["total_count"].is<uint32_t>() ||
      !json["incomplete_results"].is<bool>()) {
    Serial.println(
        "[GitHub] Resposta de contagem sem total_count/incomplete_results.");
    return GitHubStatus::RequestFailed;
  }
  count = json["total_count"].as<uint32_t>();
  incomplete = json["incomplete_results"].as<bool>();
  return GitHubStatus::Ok;
}

}  // namespace

const char* githubStatusToString(GitHubStatus status) {
  switch (status) {
    case GitHubStatus::Loading:
      return "LOADING";
    case GitHubStatus::Ok:
      return "OK";
    case GitHubStatus::Offline:
      return "OFFLINE";
    case GitHubStatus::NotConfigured:
      return "NOT_CONFIGURED";
    case GitHubStatus::ProfileNotFound:
      return "PROFILE_NOT_FOUND";
    case GitHubStatus::AuthFailed:
      return "AUTH_FAILED";
    case GitHubStatus::RateLimited:
      return "RATE_LIMITED";
    case GitHubStatus::RequestFailed:
      return "REQUEST_FAILED";
  }
  return "UNKNOWN";
}

GitHubService::GitHubService(const char* username, const char* token)
    : _username(username), _token(token) {}

bool GitHubService::isConfigured() const {
  return validLogin(_username);
}

GitHubStatus GitHubService::fetchProfile(GitHubProfile& profile) {
  _retryIntervalMs = 0;
  const time_t now = time(nullptr);
  if (now < kFirstValidTime) {
    Serial.printf("[GitHub] Aguardando sincronizacao NTP (epoch=%ld)\n",
                  static_cast<long>(now));
    return GitHubStatus::Loading;
  }

  Serial.printf("[GitHub] Consultando perfil '%s' (token=%s)\n",
                _username, (*_token ? "configurado" : "vazio"));

  JsonDocument filter;
  filter["login"] = true;
  filter["name"] = true;
  filter["public_repos"] = true;
  JsonDocument json;
  auto status = getJson(String("/users/") + _username, _token, filter, json,
                        _retryIntervalMs);
  if (status != GitHubStatus::Ok) {
    return status;
  }
  const char* login = json["login"] | "";
  if (!validLogin(login) || !json["public_repos"].is<uint32_t>()) {
    Serial.println("[GitHub] Resposta de /users sem login ou public_repos validos.");
    return GitHubStatus::RequestFailed;
  }

  GitHubProfile updated;
  strlcpy(updated.login, login, sizeof(updated.login));
  const char* name = json["name"] | "";
  strlcpy(updated.name, *name ? name : login, sizeof(updated.name));
  updated.publicRepos = json["public_repos"].as<uint32_t>();

  const time_t cutoff = now - kCommitPeriodSeconds;
  struct tm utc;
  gmtime_r(&cutoff, &utc);
  char timestamp[sizeof("YYYY-MM-DDTHH:MM:SSZ")];
  strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%SZ", &utc);

  const String author = String("author%3A") + updated.login;
  vTaskDelay(pdMS_TO_TICKS(100));
  const String commitsQuery = String("/search/commits?per_page=1&q=") +
                              author + "+author-date%3A%3E" + timestamp;
  status = getCount(commitsQuery, _token, _retryIntervalMs,
                    updated.recentCommits, updated.commitsIncomplete);
  if (status != GitHubStatus::Ok) {
    return status;
  }
  vTaskDelay(pdMS_TO_TICKS(100));
  const String pullRequestsQuery = String("/search/issues?per_page=1&q=") +
                                   author + "+is%3Apr+is%3Aopen";
  status = getCount(pullRequestsQuery, _token, _retryIntervalMs,
                    updated.openPullRequests, updated.pullRequestsIncomplete);
  if (status == GitHubStatus::Ok) {
    profile = updated;
    Serial.printf(
        "[GitHub] Perfil atualizado: @%s | repos=%lu | commits30d=%lu | PRs=%lu\n",
        profile.login, static_cast<unsigned long>(profile.publicRepos),
        static_cast<unsigned long>(profile.recentCommits),
        static_cast<unsigned long>(profile.openPullRequests));
  }
  return status;
}
