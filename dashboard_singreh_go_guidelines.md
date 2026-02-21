# Dashboard SINGREH (GO) - Guia de Arquitetura e Implementacao (ESP32 + TFT)

## 1) Resumo
Tela dedicada para monitoramento hidrologico de Goias, aberta pelo **Card 4 (SINGREH)**, com:
- nivel atual (m)
- variacao (delta)
- tendencia
- vazao (quando disponivel)
- chuva acumulada (24h e 72h)
- ultima atualizacao e idade do dado
- status de conectividade e erro/fonte

## 2) Pesquisa (fontes oficiais e boas praticas)

### Fontes hidrologicas oficiais (SINGREH/ANA)
1. ANA Telemetria WebService (`ServiceANA`)
- WSDL: https://www.ana.gov.br/telemetria1ws/ServiceANA.asmx?WSDL
- Relevancia: define metodos oficiais `DadosHidrometeorologicosGerais`, `ListaEstacoesTelemetricas`, `HidroInventario`.

2. Metodo `DadosHidrometeorologicosGerais`
- Doc: https://www.ana.gov.br/telemetria1ws/ServiceANA.asmx?op=DadosHidrometeorologicosGerais
- Relevancia: retorna serie temporal com `DataHora`, `NivelFinal`, `VazaoFinal`, `ChuvaFinal`, etc.

3. Metodo `ListaEstacoesTelemetricas`
- Doc: https://www.ana.gov.br/telemetria1ws/ServiceANA.asmx?op=ListaEstacoesTelemetricas
- Relevancia: descoberta de estacoes e metadados por municipio/UF.

4. Metodo `HidroInventario`
- Doc: https://www.ana.gov.br/telemetria1ws/ServiceANA.asmx?op=HidroInventario
- Relevancia: metadados detalhados (rio, municipio, estado, tipo estacao).

5. SNIRH / Hidroweb
- Portal: https://www.snirh.gov.br/hidroweb/
- Relevancia: base oficial historica; util como camada adicional de verificacao/offline.

### Referencias de UI para telas pequenas
1. LVGL - principios de refresh/render
- https://docs.lvgl.io/master/details/main-modules/display/refreshing.html
- Relevancia: evitar redraw total e flicker.

2. WCAG contraste minimo
- https://www.w3.org/WAI/WCAG22/Understanding/contrast-minimum
- Relevancia: legibilidade em telas pequenas e em campo.

3. Material interaction states
- https://m3.material.io/foundations/interaction/states/overview
- Relevancia: feedback de estado/pressao e clareza de acoes de toque.

## 3) Padrroes de layout analisados

### Layout A - Hero + Sparkline + Grid (escolhido)
- Header: SINGREH-GO + hora
- Hero: estacao principal + nivel + tendencia + rio
- Sparkline: nivel (ultimas amostras)
- Grid: vazao, chuva24h, chuva72h, ultima leitura
- Footer: Wi-Fi + fonte + idade/erro

Prós: leitura rapida, baixo custo de render, robusto em TFT pequeno.

### Layout B - Lista de estacoes + detalhe abaixo
- Linha por estacao (nome/status)
- Painel inferior com metrica da selecionada

Prós: multiestacao.
Contras: toque mais complexo e texto denso.

### Layout C - Resumo por bacia
- cards por bacia com status semaforico
- drill-down por toque

Prós: visao macro.
Contras: requer curadoria/limiares mais complexos.

## 4) Dados obrigatorios e mapeamento

Implementado no Card 4/SINGREH:
- Nivel atual: `NivelFinal` (fallback `NivelSensor`), convertido de cm -> m
- Delta: diferenca entre duas leituras mais recentes
- Tendencia: comparacao de janela curta (3-8 pontos)
- Vazao: `VazaoFinal` (quando existir)
- Chuva 24h/72h: soma de `ChuvaFinal` (fallback `ChuvaAcumAdotada`)
- Timestamp ultima leitura: `DataHora`
- Idade do dado: `millis() - lastSuccessMs`

Observacao:
- Nem toda estacao possui todas as variaveis (ex.: vazao pode vir vazio).

## 5) Endpoints usados (no firmware)

1. Serie hidrometeorologica da estacao
- `GET /DadosHidrometeorologicosGerais?codEstacao={codigo}&dataInicio=dd/MM/yyyy&dataFim=dd/MM/yyyy`
- Campos: `DataHora`, `NivelFinal`, `NivelSensor`, `VazaoFinal`, `ChuvaFinal`, `ChuvaAcumAdotada`

2. Metadados de estacao
- `GET /HidroInventario?codEstDE={codigo}&codEstATE={codigo}&...`
- Campos: `Nome`, `nmMunicipio`, `nmEstado`, `RioNome`

3. Descoberta de estacoes telemetricas
- `GET /ListaEstacoesTelemetricas?statusEstacoes=0&origem=0`
- Campo-chave: `Municipio-UF` (filtro `-GO`)

## 6) Atualizacao e resiliencia (ESP32)
- Fetch SINGREH: 10 min (`SINGREH_FETCH_INTERVAL_MS`)
- Retry em falha: 1 min (`SINGREH_RETRY_FAIL_MS`)
- UI: 1s, somente regioes alteradas (sem redraw total)
- Cache ultimo dado valido em RAM
- Em erro: manter ultimo valor + status `stale`

## 7) Estrutura de codigo recomendada
- `fetchSingrehData()`
- `fetchSingrehStationMeta()`
- `fetchSingrehSeriesForStation()`
- `drawSingrehLayout()`
- `renderSingrehDynamic()`
- `drawSingrehSparkline()`
- `switchToSingreh()` / `handleSingrehTouch()`

## 8) Memoria e performance
- XML de 72h pode ser grande; manter janela curta (72h) para reduzir heap.
- Parsing por `String` + tags especificas (evita parser XML completo no MCU).
- Redraw incremental com cache de texto para reduzir flicker.
- `ArduinoJson` mantido para telas JSON (finance/clima); SINGREH usa XML textual.

## 9) Checklist de validacao
- [ ] Card 4 mostra `SINGREH` e abre `SCREEN_SINGREH`
- [ ] Botao `MENU` volta para HOME
- [ ] Nivel em **metros** (cm->m aplicado)
- [ ] Delta de nivel coerente entre leituras
- [ ] Chuva24h/72h coerente com serie recebida
- [ ] Timestamp e idade atualizando corretamente
- [ ] Timezone/NTP em `America/Sao_Paulo` (BRT3)
- [ ] Em falha de API, manter ultimo valor + footer com erro/stale

## 10) Limitacoes conhecidas
- Algumas estacoes nao publicam vazao/chuva continuamente.
- Dependencia de disponibilidade do endpoint ANA TelemetriaWS.
- Para multiestacao em paralelo, ideal usar um backend intermediario para agregacao e cache.
