#pragma once

#include <stdint.h>

enum class ChatGPTStatus : uint8_t {
  Loading = 0,
  Ok,
  Offline,
  NotConfigured,
  AuthFailed,
  CodexMissing,
  CodexAuthRequired,
  RequestFailed,
};

const char* chatgptStatusToString(ChatGPTStatus status);

struct ChatGPTConfig {
  const char* host = "";
  uint16_t port = 8443;
  const char* token = "";
  const char* rootCaPem = "";
  uint32_t pollIntervalMs = 60000;
  uint32_t timeoutMs = 10000;
};

struct ChatGPTUsageData {
  char plan[24] = {};
  char limitScope[24] = {};
  char tokenScope[16] = {};
  bool online = false;
  bool stale = false;
  bool codingActive = false;

  bool hasFiveHour = false;
  uint8_t fiveHourRemaining = 0;
  int64_t fiveHourResetAt = 0;
  uint32_t fiveHourWindowMins = 0;

  bool hasWeekly = false;
  uint8_t weeklyRemaining = 0;
  int64_t weeklyResetAt = 0;
  uint32_t weeklyWindowMins = 0;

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

struct ChatGPTSnapshot {
  ChatGPTStatus status = ChatGPTStatus::Loading;
  bool hasData = false;
  ChatGPTUsageData data;
};

class ChatGPTService {
 public:
  explicit ChatGPTService(const ChatGPTConfig& config);
  bool isConfigured() const;
  ChatGPTStatus fetchUsage(ChatGPTUsageData& outData);
  uint32_t nextIntervalMs(ChatGPTStatus lastStatus) const;

 private:
  ChatGPTConfig _config;
  uint8_t _consecutiveFailures = 0;
};
