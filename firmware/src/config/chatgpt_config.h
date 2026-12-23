#pragma once

#include "secrets.h"
#include "services/chatgpt_service.h"

#ifndef CHATGPT_SERVER_HOST
#define CHATGPT_SERVER_HOST ""
#endif

#ifndef CHATGPT_SERVER_PORT
#define CHATGPT_SERVER_PORT 8443
#endif

#ifndef CHATGPT_SERVER_TOKEN
#define CHATGPT_SERVER_TOKEN ""
#endif

#ifndef CHATGPT_SERVER_POLL_MS
#define CHATGPT_SERVER_POLL_MS 60000
#endif

#ifndef CHATGPT_SERVER_TIMEOUT_MS
#define CHATGPT_SERVER_TIMEOUT_MS 10000
#endif

#ifndef CHATGPT_SERVER_CA_CERT
#define CHATGPT_SERVER_CA_CERT ""
#endif

namespace chatgpt_config {

inline ChatGPTConfig getConfig() {
  ChatGPTConfig cfg;
  cfg.host = CHATGPT_SERVER_HOST;
  cfg.port = static_cast<uint16_t>(CHATGPT_SERVER_PORT);
  cfg.token = CHATGPT_SERVER_TOKEN;
  cfg.rootCaPem = CHATGPT_SERVER_CA_CERT;
  cfg.pollIntervalMs = static_cast<uint32_t>(CHATGPT_SERVER_POLL_MS);
  cfg.timeoutMs = static_cast<uint32_t>(CHATGPT_SERVER_TIMEOUT_MS);
  return cfg;
}

}  // namespace chatgpt_config
