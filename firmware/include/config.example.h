#pragma once
// ============================================================
//  Notch Buddy — Modelo de configuracao do usuario
// ------------------------------------------------------------
//  COMO USAR:
//  1. Copie este arquivo para firmware/include/config.h
//  2. Descomente e ajuste as opcoes desejadas abaixo.
//  3. firmware/include/config.h esta no .gitignore e nunca e
//     enviado ao Git. Se nao existir, o firmware compila com
//     os valores padrao definidos em src/config/user_config.h.
// ============================================================

// ── Telas ativas (true = ativa, false = oculta/sem polling) ─
// Se todas estiverem false, a tela de Rostos e reativada automaticamente.
// #define SHOW_FACE        true   // Rostos animados do Buddy
// #define SHOW_SPOTIFY     true   // Faixa atual do Spotify
// #define SHOW_GITHUB      true   // Estatisticas do perfil GitHub
// #define SHOW_CLOCK       true   // Relogio e data via NTP
// #define SHOW_WEATHER     true   // Clima atual (Open-Meteo)
// #define SHOW_CHATGPT     false  // Monitor ChatGPT Plus / Codex (servidor local)
// #define SHOW_ANTIGRAVITY false  // Monitor Gemini / Antigravity (servidor local)

// ── Rotacao automatica ──────────────────────────────────────
// Tempo em milissegundos entre trocas automaticas de tela (0 = desativada).
// #define AUTO_ROTATE_INTERVAL_MS 30000UL

// ── Fuso horario e Clima ────────────────────────────────────
// #define TZ_OFFSET_HOURS -3L        // BRT (UTC-3)
// #define WEATHER_LAT     -23.5505   // Sao Paulo
// #define WEATHER_LON     -46.6333   // Sao Paulo

// ── Brilho e economia de energia (AMOLED) ───────────────────
// Brilho na bateria, no cabo USB e reduzido (10 a 255). Timeouts em ms (0 = desativado).
// #define DISPLAY_BRIGHTNESS       170
// #define DISPLAY_USB_BRIGHTNESS   220
// #define DISPLAY_DIM_BRIGHTNESS   60
// #define DISPLAY_DIM_TIMEOUT_MS   60000UL   // 1 min sem toque -> escurece
// #define DISPLAY_SLEEP_TIMEOUT_MS 300000UL  // 5 min sem toque -> apaga tela

// ── Monitoramento de bateria (LiPo via ADC) ─────────────────
// #define SHOW_BATTERY_HUD      true
// #define BATTERY_ADC_PIN       4       // GPIO4 (BAT_ADC) na Waveshare 1.64"
// #define BATTERY_DIVIDER_RATIO 3.0f    // Divisor 200k/100k na Waveshare 1.64" (3x)
// #define BATTERY_LOW_SLEEP_MV  3300    // Deep sleep em tensao critica (0 = desativado)
