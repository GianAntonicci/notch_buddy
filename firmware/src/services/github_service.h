#pragma once

#include <stdint.h>

enum class GitHubStatus : uint8_t {
  Loading,
  Ok,
  Offline,
  NotConfigured,
  ProfileNotFound,
  AuthFailed,
  RateLimited,
  RequestFailed,
};

const char* githubStatusToString(GitHubStatus status);

struct GitHubProfile {
  char login[40] = {};
  char name[256] = {};
  uint32_t publicRepos = 0;
  uint32_t recentCommits = 0;
  uint32_t openPullRequests = 0;
  bool commitsIncomplete = false;
  bool pullRequestsIncomplete = false;
};

struct GitHubSnapshot {
  GitHubStatus status = GitHubStatus::Loading;
  bool hasProfile = false;
  GitHubProfile profile;
};

class GitHubService {
 public:
  GitHubService(const char* username, const char* token);
  bool isConfigured() const;
  GitHubStatus fetchProfile(GitHubProfile& profile);
  uint32_t retryIntervalMs() const { return _retryIntervalMs; }

 private:
  const char* _username;
  const char* _token;
  uint32_t _retryIntervalMs = 0;
};
