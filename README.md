# Notch Buddy — ESP32-S3 Touch AMOLED 1.64"

Assistente de mesa interativo rodando em um **Waveshare ESP32-S3 Touch AMOLED 1.64"** (modo paisagem `456x280`), com rostos animados minimalistas de alto contraste e painéis em tempo real conectados a APIs externas.

---

## Telas e Recursos

### 1. Rostos Animados (Tela Inicial)
O aparelho liga exibindo um rosto minimalista de alto contraste otimizado para AMOLED, composto por dois olhos expressivos e detalhes animados em tempo real (sobrancelhas, gota de suor, lágrima, bochechas, pontinhos de pensamento e `Zzz`).

- **8 expressões animadas:** **Neutro**, **Feliz**, **Raiva**, **Medo**, **Triste**, **Surpreso**, **Pensando** e **Sono**.
- **Expressão diferente a cada inicialização:** usa `esp_random()` com persistência em NVS (`Preferences`) para nunca repetir a mesma expressão do boot anterior.
- **Interface desacoplada:** `FaceScreen::setExpression(ExpressionType)`.

| Neutro | Feliz | Raiva | Medo |
| :---: | :---: | :---: | :---: |
| ![Neutro](docs/faces/01_neutro.png) | ![Feliz](docs/faces/02_feliz.png) | ![Raiva](docs/faces/03_raiva.png) | ![Medo](docs/faces/04_medo.png) |

| Triste | Surpreso | Pensando | Sono |
| :---: | :---: | :---: | :---: |
| ![Triste](docs/faces/05_triste.png) | ![Surpreso](docs/faces/06_surpreso.png) | ![Pensando](docs/faces/07_pensando.png) | ![Sono](docs/faces/08_sono.png) |

### 2. Spotify
- Exibe faixa atual, artista, estado de reprodução, barra de progresso e capa do álbum (decodificada via `JPEGDEC`).
- Renovação automática de token OAuth2 (`refresh_token`), tratamento de *rate limit* (`429`) e estado offline/nada tocando.

### 3. GitHub
- Exibe nome, `@login`, commits dos últimos 30 dias, PRs abertos e repositórios públicos via GitHub REST API.
- Cache em memória para manter os últimos dados visíveis em caso de queda de rede ou limite de requisições.

### 4. Relógio & Data
- Exibe hora atual, dia da semana, dia, mês e ano sincronizados automaticamente via NTP (`BRT / UTC-3`).

### 5. Clima (São Paulo)
- Consulta em tempo real via **Open-Meteo** (gratuito e sem necessidade de chave de API).
- Exibe temperatura, descrição da condição, sensação térmica, umidade, velocidade do vento e ícones coloridos `88x88` em RGB565 (sol, noite limpa, parcialmente nublado, nublado, neblina, chuva e nuvem carregada com raio em tempestades).

### 6. ChatGPT Plus / Codex
- Monitora os limites oficiais da assinatura pessoal ChatGPT/Codex (**janela de 5 horas** e **janela semanal**) via `codex app-server` local (sem chave de API paga da OpenAI), com indicadores circulares `LVGL Arc` com cor dinâmica (verde >50%, amarelo 20–50%, vermelho <20%) e contagem regressiva local atualizada a cada segundo.
- Exibe **tokens locais** (hoje e semana, com modal de detalhes ao tocar para ver entrada, saída e raciocínio) armazenados em SQLite pelo servidor intermediário Python (`server/chatgpt/`).
- Integra com o rosto do Buddy: alerta de preocupação quando um limite cai abaixo de 10% e expressão focada quando há sessão local ativa de programação.
- Guia completo de instalação, HTTPS, `systemd`/`launchd` e limitações em [server/chatgpt/README.md](server/chatgpt/README.md).

### 7. Gemini / Google Antigravity
- Monitora dinamicamente os grupos de modelos e cotas oficiais da conta Google autenticada no **Antigravity CLI (`agy usage --json`)**, com seletor de grupos por toque (sem conflitar com o swipe horizontal), dois indicadores circulares `LVGL Arc` na paleta Gemini (`#4285F4` / `#24C1E0` / `#A142F4`) e contagem regressiva local a cada segundo.
- Servidor intermediário totalmente independente em Python (`server/antigravity/`, porta padrão `8001`) com SQLite para histórico de cotas e tokens locais autorizados.
- Guia completo de instalação, HTTPS, `systemd`/`launchd` e limitações em [server/antigravity/README.md](server/antigravity/README.md).

---

## Navegação e Rotação Automática

A interface usa um `lv_tileview` 2D com controle por toque capacitivo:

- **Arrastar para o lado:** alterna entre os 8 rostos animados (na linha superior) ou entre **Spotify → GitHub → Relógio → Clima → ChatGPT → Antigravity** (na linha de apps).
- **Arrastar para baixo / cima:** alterna entre a linha de **Rostos** e a linha de **Apps** a partir de qualquer tela.
- **Rotação automática:** a cada **30 segundos** (configurável via `AUTO_ROTATE_INTERVAL_MS` em `firmware/include/config.h`), o display percorre o ciclo completo:
  ```text
  Rosto (expressão A) → Spotify → GitHub → Relógio → Clima → ChatGPT → Antigravity → Rosto (expressão B) → ...
  ```
  Qualquer toque na tela reinicia o temporizador para não interromper a navegação manual.

---

## Hardware & Stack

- **Placa:** Waveshare ESP32-S3-Touch-AMOLED-1.64 (painel físico `280x456` CO5300 QSPI rotacionado via LVGL para `456x280`, touch I2C FT3168).
- **Framework:** PlatformIO + Arduino (`espressif32`).
- **UI:** LVGL 9 (`lv_tileview`, animações leves sem `delay()` no loop de renderização).
- **Rede & JSON:** FreeRTOS worker task dedicada no Core 0, `WiFiClientSecure`, `HTTPClient`, `ArduinoJson` 7 e `JPEGDEC`.

---

## Estrutura do Projeto

```text
.
├── docs/
│   └── faces/                   # Imagens PNG de referência (456x280) das 8 expressões
└── firmware/
    ├── platformio.ini           # Configuração PlatformIO e dependências
    ├── include/
    │   ├── lv_conf.h            # Configuração do LVGL
    │   └── secrets.example.h    # Modelo de credenciais (copiar para secrets.h)
    └── src/
        ├── main.cpp             # Inicialização, worker de rede FreeRTOS e rotação automática
        ├── config/              # Pinagem, dimensões (456x280) e revisão da placa
        ├── display/             # DisplayManager (CO5300 + FT3168 + tileview 2D)
        ├── assets/              # Ícones RGB565 (GitHub e Clima)
        ├── screens/             # Telas LVGL (Face, Spotify, GitHub, Clock, Weather)
        └── services/            # Clientes HTTPS (Spotify, GitHub, Open-Meteo)
```

---

## Configuração e Compilação

### 1. Escolher quais telas ativar (`config.h`)
Copie o modelo de configuração do usuário (opcional — se não existir, usa os padrões de `config.example.h`):

```bash
cp firmware/include/config.example.h firmware/include/config.h
```

Edite `firmware/include/config.h` definindo `true` ou `false` para cada tela (`SHOW_FACE`, `SHOW_SPOTIFY`, `SHOW_GITHUB`, `SHOW_CLOCK`, `SHOW_WEATHER`, `SHOW_CHATGPT`, `SHOW_ANTIGRAVITY`), além de `AUTO_ROTATE_INTERVAL_MS`, fuso horário, coordenadas do clima, brilho/economia de energia (`DISPLAY_BRIGHTNESS`, `DISPLAY_DIM_BRIGHTNESS`, `DISPLAY_DIM_TIMEOUT_MS`, `DISPLAY_SLEEP_TIMEOUT_MS`) e monitoramento de bateria (`SHOW_BATTERY_HUD`, `BATTERY_ADC_PIN`, `BATTERY_DIVIDER_RATIO`, `BATTERY_LOW_SLEEP_MV`). Telas desativadas são puladas no swipe e na rotação automática e não fazem requisições de rede.

### Economia de Energia (Cabo USB vs. Bateria)
- **No cabo USB (alimentação externa):** opera sem limitações — CPU em `240 MHz`, `WiFi.setSleep(WIFI_PS_NONE)`, brilho máximo (`DISPLAY_USB_BRIGHTNESS = 220`), sem *auto-dim*, sem suspensão da tela e polling contínuo do Spotify.
- **Na bateria (LiPo):** alterna automaticamente para CPU em `160 MHz`, `WiFi.setSleep(WIFI_PS_MIN_MODEM)`, brilho reduzido (`DISPLAY_BRIGHTNESS = 120`), *auto-dim* após 1 min sem toque (`30/255`), apagamento do painel após 5 min sem toque (acordando por toque ou ao plugar o cabo USB, e pausando o polling de rede enquanto dorme) e Spotify consultado apenas quando a tela está ativa.
- **Bateria LiPo (ADC):** leitura periódica no `GPIO4` (`BAT_ADC`, divisor `3.0x`), indicador discreto na tela do Relógio (oculto automaticamente se não houver bateria conectada) e *deep sleep* de proteção em tensão crítica (`3300 mV` por padrão, apenas no modo bateria).

### 2. Configurar credenciais (`secrets.h`)
Copie o arquivo de exemplo e preencha suas credenciais (o arquivo `secrets.h` é ignorado pelo Git):

```bash
cp firmware/include/secrets.example.h firmware/include/secrets.h
```

Edite `firmware/include/secrets.h`:
- `WIFI_SSID` e `WIFI_PASSWORD`: sua rede Wi-Fi 2.4 GHz.
- `SPOTIFY_CLIENT_ID`, `SPOTIFY_CLIENT_SECRET` e `SPOTIFY_REFRESH_TOKEN`: credenciais OAuth2 do Spotify Web API.
- `GITHUB_USERNAME` e `GITHUB_TOKEN` *(opcional para dados públicos)*: perfil do GitHub.
- A tela de **Clima** não requer chave de API.

### 2. Revisão da placa (se necessário)
Em `firmware/src/config/display_config.h`, ajuste `WAVESHARE_AMOLED_164_V1_1`:
- `1` para revisão **V1.1** (`CS = 46`, padrão).
- `0` para revisão **V1.0** (`CS = 9`).

### 3. Compilar e gravar no ESP32-S3

```bash
# Compilar
pio run -d firmware

# Gravar na placa
pio run -d firmware -t upload

# Abrir Serial Monitor (115200 baud)
pio device monitor -d firmware -b 115200
```
