#pragma once

#include <stdint.h>

enum class AntigravityStatus : uint8_t {
  Loading = 0,
  Ok,
  Offline,
  NotConfigured,
  AuthFailed,
  CliMissing,
  AccountAuthRequired,
  RequestFailed,
};

const char* antigravityStatusToString(AntigravityStatus status);

struct AntigravityConfig {
  const char* host = "";
  uint16_t port = 8001;
  const char* token = "";
  const char* rootCaPem = "";
  uint32_t pollIntervalMs = 60000;
  uint32_t timeoutMs = 10000;
};

constexpr uint8_t kMaxAntigravityGroups = 6;
constexpr uint8_t kMaxAntigravityLimits = 3;

struct AntigravityLimit {
  bool valid = false;
  uint32_t windowMinutes = 0;
  uint8_t remainingPercent = 0;
  int64_t resetAt = 0;
};

struct AntigravityGroup {
  char id[28] = {};
  char name[36] = {};
  char modelsSummary[96] = {};
  uint8_t limitCount = 0;
  AntigravityLimit limits[kMaxAntigravityLimits];
};

struct AntigravityUsageData {
  char plan[28] = {};
  char tokenScope[16] = {};
  bool online = false;
  bool stale = false;
  bool codingActive = false;
  bool taskProcessing = false;

  uint8_t groupCount = 0;
  AntigravityGroup groups[kMaxAntigravityGroups];

  uint64_t tokensToday = 0;
  uint64_t tokensWeek = 0;
  uint64_t todayInput = 0;
  uint64_t todayOutput = 0;
  uint64_t todayCached = 0;
  uint64_t todayReasoning = 0;
  uint64_t weekInput = 0;
  uint64_t weekOutput = 0;
  uint64_t weekCached = 0;
  uint64_t weekReasoning = 0;

  int64_t updatedAt = 0;
};

struct AntigravitySnapshot {
  AntigravityStatus status = AntigravityStatus::Loading;
  bool hasData = false;
  AntigravityUsageData data;
};

class AntigravityService {
 public:
  explicit AntigravityService(const AntigravityConfig& config);
  bool isConfigured() const;
  AntigravityStatus fetchUsage(AntigravityUsageData& outData);
  uint32_t nextIntervalMs(AntigravityStatus lastStatus) const;

 private:
  AntigravityConfig _config;
  uint8_t _consecutiveFailures = 0;
};
