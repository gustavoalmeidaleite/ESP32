# STATUS ESP32 Dashboard (Card 6)

## Opções de layout

## Opção A (recomendada) — Hero + Grid + APIs
- Header: `STATUS ESP32` + Wi-Fi/IP + relógio implícito por uptime.
- Hero: Uptime + boot count + reset reason.
- Grid 2 colunas:
  - Wi-Fi
  - Memória
  - Sistema
  - Storage
- Lista APIs (5 linhas): endpoint | latência | HTTP | OK há Xs | falhas.
- Footer: última falha global.
- Vantagem: leitura rápida e boa densidade para 320x240.

## Opção B — 3 bandas horizontais
- Banda 1: conectividade e uptime.
- Banda 2: memória/sistema/storage.
- Banda 3: APIs + falhas.
- Vantagem: visual linear.
- Desvantagem: menos comparabilidade lado a lado.

## Escolha
- Opção A, por melhor equilíbrio entre legibilidade e diagnóstico imediato.

## Estruturas de dados
- `ApiMetric`:
  - `lastLatencyMs`, `lastHttpCode`, `lastOkMs`, `lastErrMs`, `okCount`, `failCount`, `lastErrMsg`
- `SystemMetrics`:
  - Wi-Fi: status/SSID/IP/GW/DNS/MAC/RSSI
  - Memória: heap livre/mínimo/tamanho/maior bloco
  - PSRAM: total/livre
  - Sistema: CPU MHz, temp (se suportado)
  - Storage: flash/sketch
  - Boot: `bootCount`, `resetReason`, `bootMs`
- Última falha global:
  - `FailureSource`, `lastFailureDetail`, `lastFailureMs`

## Funções implementadas
- `collectSystemMetrics()`
- `updateWifiMetrics()`
- `recordApiResult(...)`
- `renderStatusScreenFull()`
- `renderStatusScreenPartial()`

## Integração com o código
- Instrumentação de rede no `httpGet()` e `httpGetPlain()`:
  - mede latência com `millis()`
  - captura `HTTP code`
  - atualiza `ApiMetric` por endpoint
  - registra falha global (`WIFI/DNS/HTTP/PARSE/TIMEOUT`)
- Mapeamento de endpoint por URL: `endpointFromUrl()`.

## Navegação
- Card 6 na Home: `STATUS`
- Novo estado: `SCREEN_STATUS`
- Voltar: toque em `MENU` no header.

## Timers
- UI rápida: 1s (`renderStatusScreenPartial()`)
- Coleta sistema: 10s (`collectSystemMetrics()` no `dataTask`)
- APIs: conforme fluxos atuais já existentes no projeto

## Checklist de validação
- [ ] Card 6 abre STATUS corretamente
- [ ] MENU volta para Home sem delay
- [ ] Uptime aumenta continuamente (sem travar)
- [ ] RSSI/SSID/IP coerentes
- [ ] Heap/minHeap variam de forma plausível
- [ ] Último HTTP/latência atualizam após chamadas
- [ ] Em Wi-Fi OFF, métricas e falha global refletem erro
- [ ] Sem flicker perceptível (render parcial)
