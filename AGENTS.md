# AGENTS.md — ESP32-S3 Buddy

Instruções obrigatórias para agentes de IA que atuarem neste repositório.

## Visão Geral do Projeto

**Buddy** é um assistente de mesa interativo rodando em um **ESP32-S3 Touch AMOLED 1.64"**. A interface é organizada em telas independentes navegáveis por gesto de **arrastar para a esquerda** (swipe horizontal), permitindo alternar entre o rosto animado e painéis conectados a APIs externas.

## Hardware & Stack

- **Placa:** ESP32-S3 com tela Touch AMOLED 1.64" (**modo paisagem / horizontal, `456x280` pixels**; painel físico `280x456` rotacionado para paisagem; manter constantes de dimensão centralizadas em header de configuração).
- **Framework sugerido:** PlatformIO (Arduino ou ESP-IDF).
- **Interface Gráfica:** LVGL (uso de *Tileview* ou gerenciamento equivalente de telas para suporte nativo a swipe horizontal e animações suaves em AMOLED).
- **Conectividade:** Wi-Fi (STA) para consumo de APIs REST via HTTPS.
- **Segurança/Credenciais:** Nunca commitar tokens, chaves de API, `client_secret` ou senhas de Wi-Fi. Usar `secrets.h` (ou equivalente) listado no `.gitignore`, mantendo um `secrets.example.h` versionado.

## Arquitetura de Telas & Navegação

- **Orientação obrigatória:** **Todas as telas devem ser projetadas e renderizadas em modo paisagem (horizontal, `456x280`).**

O usuário navega arrastando o dedo **para a esquerda** para avançar de uma tela para a outra (fluxo em carrossel ou sequencial com retorno à primeira tela):

1. **Tela 1 — Rosto (Buddy):**
   - Exibe um rosto minimalista de alto contraste (ideal para AMOLED e menor risco de burn-in).
   - Deve suportar múltiplas expressões faciais (ex.: *idle/neutro*, *feliz*, *pensando*, *ouvindo música*, *focado/codando*, *sono*, *erro/offline*).
   - Expressões devem ser desacopladas da lógica de API via uma interface simples (ex.: `setExpression(ExpressionType expr)`).
   - Animações leves (piscar de olhos, transições suaves) sem bloquear a loop task ou o toque.

2. **Tela 2 — Spotify (API):**
   - Exibe informações da faixa atual ou recente obtidas via Spotify Web API (música, artista, estado de reprodução e progresso, se disponível).
   - Tratamento de *token refresh* (OAuth2), rate limit e estado offline/nada tocando.
   - Opcionalmente acionar a expressão *ouvindo música* no Buddy quando houver reprodução ativa.

3. **Tela 3 — GitHub (API):**
   - Exibe métricas/informações obtidas via GitHub REST API (ex.: contribuições recentes, commits do dia, notificações ou status de repositório configurado).
   - Cache em memória para evitar requisições excessivas e respeitar limites da API.
   - Tratamento de erro de rede/autenticação sem travar a UI.

## Diretrizes de Código

- Separar responsabilidades em módulos distintos: `display/ui`, `screens/` (uma unidade por tela), `services/` (clientes Spotify e GitHub), `config/`.
- Evitar bloqueios longos na thread principal da UI; usar tarefas FreeRTOS ou timers assíncronos para requisições HTTP/HTTPS.
- Não usar `delay()` em loops de renderização ou tratamento de toque.
- Manter baixo consumo de RAM/PSRAM e liberar buffers de resposta JSON (`ArduinoJson` ou similar) corretamente.

## Regras Obrigatórias de Git, Branches & Commit

Siga estas regras **sem exceção**:

1. **Uma nova branch por feature:** Antes de iniciar o desenvolvimento de qualquer feature, crie uma nova branch local dedicada (ex.: `feat/rosto-expressoes`, `feat/tela-spotify`, `feat/tela-github`). Nunca desenvolva nem commite diretamente na `main`.
2. **Um commit por tarefa concluída:** Cada tarefa ou alteração lógica finalizada dentro da branch deve gerar exatamente um commit isolado e descritivo. Não agrupe tarefas distintas no mesmo commit.
3. **Sem `push` ou `PR` automático:** Nunca execute `git push` nem abra Pull Request a menos que o usuário peça explicitamente na conversa. Quando o usuário solicitar um `push` ou `PR`, suba a(s) branch(es) da(s) feature(s) criada(s) para o GitHub (ex.: `git push -u origin <branch-name>`).
4. **Proibido co-autoria:** **NUNCA** adicione trailers de co-autoria na mensagem de commit (ex.: `Co-authored-by: ...`). O commit deve conter apenas o autor local do Git, sem nenhuma marca de agente no GitHub.
