# Servidor Intermediário — Monitor Gemini / Google Antigravity

Servidor independente em Python (**FastAPI + Uvicorn + SQLite + Asyncio**) que consulta as cotas reais da sua conta Google autenticada no **Google Antigravity CLI (`agy`)** via comando oficial estruturado `agy usage --json` (sem chave paga da Gemini API ou Google AI Studio) e expõe uma API REST protegida por HTTPS + Bearer Token para o ESP32-S3 Buddy.

---

## 1. Instalação e Autenticação do Antigravity CLI (`agy`)

### Arch Linux / Omarchy
```bash
# Instale o Antigravity CLI conforme a documentação oficial:
# https://antigravity.google/docs/
agy --version
```

### macOS
```bash
# Instale via instalador oficial do Google Antigravity:
# https://antigravity.google/docs/
agy --version
```

### Autenticar com sua conta Google
```bash
agy login
```
Valide se o comando oficial de cotas está funcionando:
```bash
agy usage --json
```
*(Observação: `agy usage` requer autenticação via conta Google gerenciada; não funciona quando autenticado apenas com chave da Gemini API.)*

---

## 2. Configuração do Ambiente Python

```bash
cd server/antigravity

python3 -m venv .venv
source .venv/bin/activate
pip install -r requirements.txt

cp .env.example .env
```

Gere um token secreto forte para a API local:
```bash
python3 -c "import secrets; print(secrets.token_urlsafe(32))"
```
Cole o token em `ANTIGRAVITY_SERVER_TOKEN` no arquivo `server/antigravity/.env`. A porta padrão é **8001** (`ANTIGRAVITY_SERVER_PORT=8001`).

---

## 3. Configuração de HTTPS (Certificado Validado no ESP32)

```bash
# Arch/Omarchy: sudo pacman -S mkcert
# macOS: brew install mkcert
mkcert -install
mkdir -p certs
cd certs

# Substitua pelo IP fixo local do seu computador
mkcert -cert-file server.crt -key-file server.key 192.168.1.54 localhost 127.0.0.1
```

Configure no `server/antigravity/.env`:
```env
ANTIGRAVITY_SSL_CERTFILE=certs/server.crt
ANTIGRAVITY_SSL_KEYFILE=certs/server.key
```

Para liberar no firewall (`ufw` no Linux/Omarchy):
```bash
sudo ufw allow from 192.168.1.0/24 to any port 8001 proto tcp
```

Copie o conteúdo do `rootCA.pem` (pasta de `mkcert -CAROOT`) para `ANTIGRAVITY_SERVER_CA_CERT` em `firmware/include/secrets.h`.

---

## 4. Inicialização Manual

```bash
cd server/antigravity
source .venv/bin/activate
python main.py
```

Teste os endpoints:
```bash
source .env
curl -k https://127.0.0.1:8001/api/antigravity/health
curl -k -H "Authorization: Bearer $ANTIGRAVITY_SERVER_TOKEN" https://127.0.0.1:8001/api/antigravity/usage
curl -k -H "Authorization: Bearer $ANTIGRAVITY_SERVER_TOKEN" https://127.0.0.1:8001/api/antigravity/models
curl -k -H "Authorization: Bearer $ANTIGRAVITY_SERVER_TOKEN" https://127.0.0.1:8001/api/antigravity/history
```

---

## 5. Inicialização Automática

### Linux (systemd — serviço de usuário, Arch/Omarchy)
Crie `~/.config/systemd/user/notch-buddy-antigravity.service`:

```ini
[Unit]
Description=Notch Buddy Antigravity/Gemini Usage Server
After=network-online.target

[Service]
Type=simple
WorkingDirectory=/caminho/para/notch_buddy/server/antigravity
ExecStart=/caminho/para/notch_buddy/server/antigravity/.venv/bin/python main.py
Restart=on-failure
RestartSec=5

[Install]
WantedBy=default.target
```

Ative:
```bash
systemctl --user daemon-reload
systemctl --user enable --now notch-buddy-antigravity.service
systemctl --user status notch-buddy-antigravity.service
```

### macOS (`launchd` — LaunchAgent)
Crie `~/Library/LaunchAgents/com.notchbuddy.antigravity.plist`:

```xml
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>Label</key>
  <string>com.notchbuddy.antigravity</string>
  <key>WorkingDirectory</key>
  <string>/caminho/para/notch_buddy/server/antigravity</string>
  <key>ProgramArguments</key>
  <array>
    <string>/caminho/para/notch_buddy/server/antigravity/.venv/bin/python</string>
    <string>main.py</string>
  </array>
  <key>RunAtLoad</key>
  <true/>
  <key>KeepAlive</key>
  <true/>
  <key>StandardOutPath</key>
  <string>/tmp/notchbuddy-antigravity.out.log</string>
  <key>StandardErrorPath</key>
  <string>/tmp/notchbuddy-antigravity.err.log</string>
</dict>
</plist>
```

Ative:
```bash
launchctl load -w ~/Library/LaunchAgents/com.notchbuddy.antigravity.plist
```

---

## 6. Configuração do ESP32

Em `firmware/include/secrets.h` (modelo em `firmware/include/secrets.example.h`):

```cpp
#define ANTIGRAVITY_SERVER_HOST       "192.168.1.54"
#define ANTIGRAVITY_SERVER_PORT       8001
#define ANTIGRAVITY_SERVER_TOKEN      "MESMO_TOKEN_DO_ENV"
#define ANTIGRAVITY_SERVER_POLL_MS    60000
#define ANTIGRAVITY_SERVER_TIMEOUT_MS 10000
#define ANTIGRAVITY_SERVER_CA_CERT    "-----BEGIN CERTIFICATE-----\n...\n-----END CERTIFICATE-----\n"
```

---

## 7. Testes

```bash
cd server/antigravity
source .venv/bin/activate
pytest tests -v
```

---

## 8. Fontes Reais das Métricas e Limitações

1. **Cotas oficiais (`groups[].limits[]`):** obtidas diretamente do comando oficial `agy usage --json` (Antigravity CLI v1.5.22+, validado na v1.6.2). Os grupos de modelos e suas janelas (`5h`, `weekly`, `daily`, etc.) são detectados **dinamicamente** sem nomes fixos no código. Modelos que compartilham a mesma cota aparecem juntos no mesmo grupo.
2. **Plano contratado e créditos adicionais (`plan`, `credits`):** a versão atual de `agy usage --json` (v1.6.2) não inclui o nome do plano nem saldo de AI Credits no JSON de retorno; por isso o servidor retorna `null` (e o ESP32 exibe `"Conta Google"` / `"N/D"`), ficando pronto para preencher automaticamente caso versões futuras do CLI passem a expor esses campos.
3. **Tokens locais (`tokens`, `"scope": "local"`):** o `agy usage --json` não exporta histórico global de tokens da conta Google. O servidor disponibiliza contabilização local em SQLite alimentada por telemetria local autorizada (ex.: arquivo JSONL configurado em `ANTIGRAVITY_TELEMETRY_FILE` via hook `/statusline`), sempre identificada como **"Tokens locais"** e nunca misturada com as cotas oficiais.
4. **Separação de escopos:** cotas do Antigravity **não** são assumidas como compartilhadas com Gemini Web, Gemini CLI ou Google AI Studio.
5. **Camada adaptadora:** toda coleta passa pela interface `UsageSourceAdapter` (`AgyCliAdapter`), permitindo trocar ou estender a fonte de dados no futuro sem alterar o firmware do ESP32.
