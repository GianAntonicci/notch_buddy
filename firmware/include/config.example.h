#pragma once
// ============================================================
//  Notch Buddy — Configuracao do usuario
// ------------------------------------------------------------
//  COMO USAR:
//  1. Copie este arquivo para firmware/include/config.h
//  2. Edite as opcoes abaixo (true = ativa, false = desativa).
//  3. firmware/include/config.h esta no .gitignore e nao e
//     enviado ao Git. Se nao existir, o firmware compila
//     usando os valores padrao deste arquivo.
// ============================================================

// ── Telas ativas ────────────────────────────────────────────
// Defina true para exibir a tela ou false para ocultar.
// Telas desativadas sao puladas no swipe e na rotacao automatica,
// e nao fazem nenhuma requisicao de rede.
// Se todas estiverem false, a tela de Rostos e reativada automaticamente.
#define SHOW_FACE        true   // Rostos animados do Buddy
#define SHOW_SPOTIFY     true   // Faixa atual do Spotify
#define SHOW_GITHUB      true   // Estatisticas do perfil GitHub
#define SHOW_CLOCK       true   // Relogio e data via NTP
#define SHOW_WEATHER     true   // Clima atual (Open-Meteo)
#define SHOW_CHATGPT     false  // Monitor ChatGPT Plus / Codex (requer servidor local)
#define SHOW_ANTIGRAVITY false  // Monitor Gemini / Antigravity (requer servidor local)

// ── Rotacao automatica ──────────────────────────────────────
// Tempo em milissegundos entre trocas automaticas de tela.
// Defina 0 para desativar a rotacao automatica.
#define AUTO_ROTATE_INTERVAL_MS 5000UL

// ── Fuso horario e Clima ────────────────────────────────────
#define TZ_OFFSET_HOURS -3L        // BRT (UTC-3)
#define WEATHER_LAT     -23.5505   // Sao Paulo
#define WEATHER_LON     -46.6333   // Sao Paulo

// ── Brilho do display AMOLED (10 a 255) ─────────────────────
#define DISPLAY_BRIGHTNESS 220
