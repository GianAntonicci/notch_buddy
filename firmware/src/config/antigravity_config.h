#pragma once

#include "secrets.h"
#include "services/antigravity_service.h"

#ifndef ANTIGRAVITY_SERVER_HOST
#define ANTIGRAVITY_SERVER_HOST ""
#endif

#ifndef ANTIGRAVITY_SERVER_PORT
#define ANTIGRAVITY_SERVER_PORT 8001
#endif

#ifndef ANTIGRAVITY_SERVER_TOKEN
#define ANTIGRAVITY_SERVER_TOKEN ""
#endif

#ifndef ANTIGRAVITY_SERVER_POLL_MS
#define ANTIGRAVITY_SERVER_POLL_MS 60000
#endif

#ifndef ANTIGRAVITY_SERVER_TIMEOUT_MS
#define ANTIGRAVITY_SERVER_TIMEOUT_MS 10000
#endif

#ifndef ANTIGRAVITY_SERVER_CA_CERT
#define ANTIGRAVITY_SERVER_CA_CERT ""
#endif

namespace antigravity_config {

inline AntigravityConfig getConfig() {
  AntigravityConfig cfg;
  cfg.host = ANTIGRAVITY_SERVER_HOST;
  cfg.port = static_cast<uint16_t>(ANTIGRAVITY_SERVER_PORT);
  cfg.token = ANTIGRAVITY_SERVER_TOKEN;
  cfg.rootCaPem = ANTIGRAVITY_SERVER_CA_CERT;
  cfg.pollIntervalMs = static_cast<uint32_t>(ANTIGRAVITY_SERVER_POLL_MS);
  cfg.timeoutMs = static_cast<uint32_t>(ANTIGRAVITY_SERVER_TIMEOUT_MS);
  return cfg;
}

}  // namespace antigravity_config
