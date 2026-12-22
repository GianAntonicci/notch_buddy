#include "services/github_service.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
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
  WiFiClientSecure client;
  client.useBuiltinCACertBundle();
  client.setHandshakeTimeout(5);

  HTTPClient http;
  // HTTP/1.0 lets ArduinoJson read the body directly without chunk framing.
  http.useHTTP10(true);
  http.setConnectTimeout(4000);
  http.setTimeout(4000);
  if (!http.begin(client, String(kApiHost) + path)) {
    return GitHubStatus::RequestFailed;
  }

  const char* headers[] = {"Retry-After", "X-RateLimit-Remaining",
                           "X-RateLimit-Reset"};
  http.collectHeaders(headers, 3);
  http.setUserAgent("ESP32-Buddy");
  http.addHeader("Accept", "application/vnd.github+json");
  http.addHeader("X-GitHub-Api-Version", "2022-11-28");
  if (*token) {
    http.addHeader("Authorization", String("Bearer ") + token);
  }

  const int code = http.GET();
  if (code == HTTP_CODE_OK) {
    return deserializeJson(json, http.getStream(),
                           DeserializationOption::Filter(filter))
               ? GitHubStatus::RequestFailed
               : GitHubStatus::Ok;
  }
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
    return GitHubStatus::RateLimited;
  }
  if (code == HTTP_CODE_UNAUTHORIZED || code == HTTP_CODE_FORBIDDEN) {
    return GitHubStatus::AuthFailed;
  }
  return code == HTTP_CODE_NOT_FOUND ? GitHubStatus::ProfileNotFound
                                     : GitHubStatus::RequestFailed;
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
    return GitHubStatus::RequestFailed;
  }
  count = json["total_count"].as<uint32_t>();
  incomplete = json["incomplete_results"].as<bool>();
  return GitHubStatus::Ok;
}

}  // namespace

GitHubService::GitHubService(const char* username, const char* token)
    : _username(username), _token(token) {}

bool GitHubService::isConfigured() const {
  return validLogin(_username);
}

GitHubStatus GitHubService::fetchProfile(GitHubProfile& profile) {
  _retryIntervalMs = 0;
  const time_t now = time(nullptr);
  if (now < kFirstValidTime) {
    return GitHubStatus::Loading;
  }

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
  const String commitsQuery = String("/search/commits?per_page=1&q=") +
                              author + "+author-date%3A%3E" + timestamp;
  status = getCount(commitsQuery, _token, _retryIntervalMs,
                    updated.recentCommits, updated.commitsIncomplete);
  if (status != GitHubStatus::Ok) {
    return status;
  }
  const String pullRequestsQuery = String("/search/issues?per_page=1&q=") +
                                   author + "+is%3Apr+is%3Aopen";
  status = getCount(pullRequestsQuery, _token, _retryIntervalMs,
                    updated.openPullRequests, updated.pullRequestsIncomplete);
  if (status == GitHubStatus::Ok) {
    profile = updated;
  }
  return status;
}
