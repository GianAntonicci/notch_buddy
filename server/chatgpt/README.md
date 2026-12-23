# Servidor Intermediário — Monitor ChatGPT Plus / Codex

Servidor local em Python (**FastAPI + Uvicorn + SQLite + Asyncio**) que consulta o **Codex CLI** autenticado localmente com sua conta ChatGPT (sem chave de API paga da OpenAI) via protocolo oficial JSON-RPC (`codex app-server --stdio`) e expõe uma API REST segura (HTTPS + Bearer Token) para o ESP32-S3 Buddy.

---

## 1. Pré-requisitos e Instalação do Codex

### Linux (Arch Linux / Omarchy / Ubuntu / Debian)
```bash
# Node.js / npm (no Arch/Omarchy: sudo pacman -S nodejs npm)
npm install -g @openai/codex

# Verifique a instalação
codex --version
```

### macOS
```bash
brew install node
npm install -g @openai/codex

# Verifique a instalação
codex --version
```

### Autenticar o Codex com sua conta ChatGPT Plus/Pro
```bash
codex login
```
Siga o fluxo OAuth no navegador utilizando sua conta ChatGPT pessoal (não use `OPENAI_API_KEY`).

---

## 2. Configuração do Ambiente Python

```bash
cd server/chatgpt

# Criar virtualenv e instalar dependências
python3 -m venv .venv
source .venv/bin/activate
pip install -r requirements.txt

# Copiar configuração de exemplo
cp .env.example .env
```

Gere um token secreto forte para a comunicação local entre o ESP32 e o servidor:

```bash
python3 -c "import secrets; print(secrets.token_urlsafe(32))"
```

Cole o valor gerado em `CHATGPT_SERVER_TOKEN` no arquivo `server/chatgpt/.env`.

---

## 3. Configuração de HTTPS (Certificado Validado no ESP32)

O firmware do ESP32 exige **HTTPS com validação de certificado** (não desabilita TLS em produção). A forma mais simples em rede local é usar `mkcert`:

### Instalar `mkcert`
- **Arch Linux / Omarchy:** `sudo pacman -S mkcert`
- **macOS:** `brew install mkcert`

### Gerar CA local e certificado para o IP da máquina
```bash
mkcert -install
mkdir -p server/chatgpt/certs
cd server/chatgpt/certs

# Substitua 192.168.1.100 pelo IP fixo local do seu computador
mkcert -cert-file server.crt -key-file server.key 192.168.1.100 localhost 127.0.0.1
```

Configure os caminhos no `server/chatgpt/.env`:
```env
CHATGPT_SSL_CERTFILE=certs/server.crt
CHATGPT_SSL_KEYFILE=certs/server.key
```

Para que o ESP32 valide o certificado, copie o conteúdo do CA raiz do `mkcert` (localizado em `mkcert -CAROOT`, arquivo `rootCA.pem`) para a macro `CHATGPT_SERVER_CA_CERT` em `firmware/include/secrets.h`:

```cpp
#define CHATGPT_SERVER_CA_CERT \
"-----BEGIN CERTIFICATE-----\n" \
"...\n" \
"-----END CERTIFICATE-----\n"
```

*(Caso exponha o servidor atrás de um proxy reverso com certificado público Let's Encrypt, basta deixar `CHATGPT_SERVER_CA_CERT` vazio `""` para usar o bundle de CAs embutido no ESP32.)*

---

## 4. Inicialização Manual

```bash
cd server/chatgpt
source .venv/bin/activate
python main.py
```

Teste os endpoints localmente:
```bash
curl -k https://127.0.0.1:8443/api/chatgpt/health
curl -k -H "Authorization: Bearer SEU_TOKEN" https://127.0.0.1:8443/api/chatgpt/usage
curl -k -H "Authorization: Bearer SEU_TOKEN" https://127.0.0.1:8443/api/chatgpt/history
```

---

## 5. Inicialização Automática

### Linux (systemd — serviço de usuário, funciona em Arch/Omarchy)
Crie `~/.config/systemd/user/notch-buddy-chatgpt.service`:

```ini
[Unit]
Description=Notch Buddy ChatGPT/Codex Usage Server
After=network-online.target

[Service]
Type=simple
WorkingDirectory=/caminho/para/notch_buddy/server/chatgpt
ExecStart=/caminho/para/notch_buddy/server/chatgpt/.venv/bin/python main.py
Restart=on-failure
RestartSec=5

[Install]
WantedBy=default.target
```

Ative o serviço:
```bash
systemctl --user daemon-reload
systemctl --user enable --now notch-buddy-chatgpt.service
systemctl --user status notch-buddy-chatgpt.service
```

### macOS (`launchd` — LaunchAgent)
Crie `~/Library/LaunchAgents/com.notchbuddy.chatgpt.plist`:

```xml
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>Label</key>
  <string>com.notchbuddy.chatgpt</string>
  <key>WorkingDirectory</key>
  <string>/caminho/para/notch_buddy/server/chatgpt</string>
  <key>ProgramArguments</key>
  <array>
    <string>/caminho/para/notch_buddy/server/chatgpt/.venv/bin/python</string>
    <string>main.py</string>
  </array>
  <key>RunAtLoad</key>
  <true/>
  <key>KeepAlive</key>
  <true/>
  <key>StandardOutPath</key>
  <string>/tmp/notchbuddy-chatgpt.out.log</string>
  <key>StandardErrorPath</key>
  <string>/tmp/notchbuddy-chatgpt.err.log</string>
</dict>
</plist>
```

Ative o agente:
```bash
launchctl load -w ~/Library/LaunchAgents/com.notchbuddy.chatgpt.plist
```

---

## 6. Configuração do ESP32

Em `firmware/include/secrets.h` (baseado em `firmware/include/secrets.example.h`):

```cpp
#define CHATGPT_SERVER_HOST       "192.168.1.100"
#define CHATGPT_SERVER_PORT       8443
#define CHATGPT_SERVER_TOKEN      "MESMO_TOKEN_DO_ENV"
#define CHATGPT_SERVER_POLL_MS    60000
#define CHATGPT_SERVER_TIMEOUT_MS 10000
#define CHATGPT_SERVER_CA_CERT    "-----BEGIN CERTIFICATE-----\n...\n-----END CERTIFICATE-----\n"
```

---

## 7. Testes

```bash
cd server/chatgpt
source .venv/bin/activate
pytest tests -v
```

---

## 8. Limitações Reais da Integração

1. **Escopo oficial dos limites:** os percentuais de **5 horas** e **semanal** vêm diretamente dos métodos oficiais `account/read` e `account/rateLimits/read` do `codex app-server`. Cada janela é identificada pela sua duração (`windowDurationMins`: ~300 min para 5 horas, ~10080 min para semanal) e nunca estimada a partir de tokens.
2. **Escopo dos tokens contabilizados (`"scope": "local"`):**
   - O servidor contabiliza eventos `thread/tokenUsage/updated` recebidos pela instância ativa do `codex app-server` **e** também faz leitura incremental dos arquivos locais em `~/.codex/sessions/**/*.jsonl` (sessões do Codex CLI nesta máquina).
   - Uma instância do `codex app-server` **não** recebe automaticamente eventos de sessões web em `chatgpt.com` nem de outras máquinas. Por isso, a interface sempre identifica essa métrica como **"Tokens locais"** e nunca a mistura com os limites oficiais da assinatura.
3. **Métricas indisponíveis:** quando algum limite ou timestamp não é fornecido pela conta/backend, o servidor retorna `null` e o ESP32 exibe `"N/D"` (nunca valores simulados).
4. **Offline / Cache:** caso o `codex` esteja ausente, deslogado ou indisponível, o servidor retorna o último snapshot válido do SQLite com `"stale": true` e `"online": false`, e o ESP32 indica visualmente o estado `"Cache"` / `"Offline"`.
