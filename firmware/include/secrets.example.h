#pragma once

#define WIFI_SSID             "SEU_WIFI"
#define WIFI_PASSWORD         "SUA_SENHA"

#define SPOTIFY_CLIENT_ID     "SEU_CLIENT_ID"
#define SPOTIFY_CLIENT_SECRET "SEU_CLIENT_SECRET"
#define SPOTIFY_REFRESH_TOKEN "SEU_REFRESH_TOKEN"

#define GITHUB_USERNAME       "SEU_GITHUB_USERNAME"
#define GITHUB_TOKEN          ""  // Opcional para dados públicos.

// Servidor intermediário local do monitor ChatGPT Plus / Codex (HTTPS)
#define CHATGPT_SERVER_HOST       "192.168.1.100"
#define CHATGPT_SERVER_PORT       8443
#define CHATGPT_SERVER_TOKEN      "SEU_TOKEN_DO_SERVIDOR_LOCAL"
#define CHATGPT_SERVER_POLL_MS    60000
#define CHATGPT_SERVER_TIMEOUT_MS 10000
// Certificado CA raiz em PEM (ex.: mkcert rootCA.pem) para validar HTTPS local.
// Deixe vazio para usar o bundle de CAs embutido no ESP32 (ex.: domínio com Let's Encrypt).
#define CHATGPT_SERVER_CA_CERT    ""

// Servidor intermediário local do monitor Gemini / Google Antigravity (HTTPS)
#define ANTIGRAVITY_SERVER_HOST       "192.168.1.100"
#define ANTIGRAVITY_SERVER_PORT       8001
#define ANTIGRAVITY_SERVER_TOKEN      "SEU_TOKEN_ANTIGRAVITY_LOCAL"
#define ANTIGRAVITY_SERVER_POLL_MS    60000
#define ANTIGRAVITY_SERVER_TIMEOUT_MS 10000
#define ANTIGRAVITY_SERVER_CA_CERT    ""

