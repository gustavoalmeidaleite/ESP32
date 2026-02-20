# Dashboard Finance UI Guidelines (ESP32 + TFT 2.8" 240x320 Touch)

## Resumo Executivo: 10 regras de ouro (glanceable em 240x320)

1. Mostre primeiro o que muda decisao em segundos: preco atual, variacao % e status de conectividade.
2. Evite tela "cheia": 1 destaque principal + 4-6 metricas secundarias maximo na Home.
3. Priorize leitura em 1 segundo: numeros grandes, poucos ruidos visuais, contraste alto.
4. Nao redesenhe tela inteira em loop; atualize so regioes alteradas (dirty rectangles).
5. Use escala de toque realista para dedo: alvo de 40-48 px (ideal >= 44 px quando possivel).
6. Defina semantica fixa de cor (alta/baixa/alerta) e nunca use apenas cor para indicar estado.
7. Use sparklines curtas por ativo para tendencia (nao substituem o valor atual).
8. Diferencie "dado indisponivel" de "zero" e mostre idade dos dados (timestamp + stale).
9. Ajuste a frequencia por tipo de dado (BTC/FX mais rapido, indices mais lento) para poupar CPU/rede.
10. Trate falhas como estado de produto, nao excecao: sem Wi-Fi, API 401/429, timeout, NTP fora.

---

## 1) Arquitetura de Informacao

### 1.1 Home (visao geral)
Objetivo: leitura em 2-5 segundos.

Conteudo recomendado:
- BTC/USD
- BTC/BRL
- USD/BRL
- IBOV (ou proxy)
- S&P 500
- 2-4 indicadores macro auxiliares

Acoes:
- Tap no card -> abre detalhe do ativo
- Swipe horizontal -> alterna pagina (Home 1 / Home 2)
- Long press em card -> fixa ativo principal

### 1.2 Detalhe do ativo
Objetivo: contexto rapido sem virar terminal de trading.

Conteudo:
- Preco atual
- Variacao diaria (% e absoluto)
- Sparkline ou grafico principal (1D, 1W, 1M)
- Max/Min do periodo
- Horario da ultima atualizacao

Acoes:
- Chips de timeframe: 1D, 1W, 1M
- Botao voltar

### 1.3 Configuracoes
Objetivo: ajustes operacionais.

Blocos:
- Wi-Fi: SSID, estado, reconectar
- API: endpoint, chave (quando necessario), teste de conectividade
- Atualizacao: 5s / 10s / 30s / 60s
- Energia: brilho, modo economia
- Sistema: hora/NTP, versao, reiniciar

---

## 2) Indicadores recomendados (alem de BTC/USD, USD/BRL, IBOV, S&P 500)

Sugestao pratica (escolha 2-4):

1. VIX
- Por que: proxy de aversao a risco no mercado americano.
- Uso: alerta de regime (calmo vs estressado).

2. Treasury 10Y (US10Y)
- Por que: referencia de taxa longa e "custo do dinheiro" global.
- Uso: contexto para equities e dolar.

3. Ouro (XAU/USD)
- Por que: termometro de busca por protecao e risco geopolitico.
- Uso: confirmacao de risk-off.

4. WTI (petroleo)
- Por que: pressao de inflacao e atividade global.
- Uso: leitura macro complementar.

Observacao: isso e uma recomendacao de design/informacao, nao conselho financeiro.

---

## 3) Layout e Grid (240x320 retrato + 320x240 paisagem)

### 3.1 Tokens de espacamento
Use grade de 4 px com preferencia por 8 px.

| Token | Valor |
|---|---:|
| `space-1` | 4 px |
| `space-2` | 8 px |
| `space-3` | 12 px |
| `space-4` | 16 px |
| `radius-sm` | 6 px |
| `radius-md` | 10 px |

### 3.2 Safe areas e margens
- Margem externa: 8 px (minimo), 12 px (ideal)
- Gap entre cards: 8 px
- Area clicavel perto de borda: evite alvos encostados nos 4 cantos

### 3.3 Grid retrato (240x320)
- Header: 32 px (status + hora + Wi-Fi)
- Conteudo: 320-32-8(rodape opcional) = ~280 px
- Estrategia:
  - Card principal: largura util, altura 72-88 px
  - Grid secundario: 2 colunas de cards pequenos

### 3.4 Grid paisagem (320x240)
- Coluna esquerda: ativo principal + sparkline
- Coluna direita: lista curta de indicadores
- Evite 3 colunas em 320x240: fica apertado para toque

---

## 4) Tipografia e Numeros

### 4.1 Tamanhos recomendados

| Papel | Tamanho (px) | Peso | Uso |
|---|---:|---|---|
| Preco principal | 28-34 | Bold | BTC/USD destaque |
| Preco secundario | 18-22 | Semibold | cards auxiliares |
| Variacao % | 16-18 | Semibold | cor + seta |
| Label | 12-14 | Regular/Semibold | nome de ativo |
| Meta/status | 10-12 | Regular | timestamp/erros |

### 4.2 Regras
- Minimo legivel para texto funcional: 12 px.
- Use numeros tabulares/monoespacados para reduzir "pulo" visual.
- Alinhe valores a direita em listas de cotacao.
- Evite mais de 2 casas para precos altos (ex.: BTC/USD).
- Para USD/BRL: 4 casas pode ser util (ex.: 5.2041).
- Timestamp padrao: `HH:MM:SS` + indicador de "idade" (`ha 8s`).

### 4.3 Formatos
- Milhar com separador local.
- Sinal explicito em variacao: `+1.23%` / `-0.77%`.
- Sempre mostrar moeda no contexto (`USD`, `BRL`, `pts`).

---

## 5) Cores e Tema (fundo preto + texto azul)

### 5.1 Paleta curta (recomendada)

| Papel | Cor sugerida | Hex |
|---|---|---|
| Fundo base | Preto | `#000000` |
| Superficie card | Azul-escuro | `#071226` |
| Texto primario | Azul claro | `#39A0FF` |
| Texto secundario | Azul acinzentado | `#7FB8E6` |
| Positivo | Verde | `#19C37D` |
| Negativo | Vermelho | `#FF5A67` |
| Alerta/stale | Amarelo | `#FFC857` |

### 5.2 Contraste e acessibilidade
- Texto normal: alvo >= 4.5:1.
- Texto grande: >= 3:1.
- Elementos nao-textuais importantes (bordas/indicadores): contraste perceptivel.
- Nunca dependa so da cor: use seta, sinal `+/-`, icone, texto curto.

### 5.3 Daltonismo
- Alta/baixa: cor + seta (`up/down`) + sinal numerico.
- Em grafico com 2+ series, use tambem padrao/estilo de linha.

---

## 6) Componentes UI

### 6.1 Card de ativo
Minimo:
- Ticker (BTC/USD)
- Preco
- Variacao %
- Sparkline (opcional)
- "Atualizado ha Xs"

### 6.2 Chips de timeframe
- `1D`, `1W`, `1M`, `YTD`
- Altura 32-36 px
- Estado ativo bem claro (fill + borda)

### 6.3 Botoes e tabs

| Elemento | Minimo recomendado |
|---|---:|
| Alvo touch | 40x40 px (ideal 44-48 px) |
| Altura botao principal | 44-48 px |
| Gap entre alvos | 8 px |

### 6.4 Toasts/tooltips
- Toast curto (2-3 s): "API indisponivel", "Reconectado".
- Tooltip em tela pequena: evite; prefira painel de detalhe.

### 6.5 Estados de componente
- `pressed`: mudanca breve de brilho/cor (80-120 ms)
- `disabled`: contraste reduzido + icone bloqueio quando relevante

---

## 7) Interacao Touch

### 7.1 Gestos permitidos
- Tap: principal
- Long press: acao secundaria/contexto
- Swipe horizontal: troca tela
- Evite gestos complexos em resistivo (pinch/rota)

### 7.2 Debounce e filtro
- Debounce toque: 50-120 ms
- Aceitacao de tap: 1-2 leituras consistentes
- Para painel resistivo (XPT2046), usar mediana de 3-5 amostras melhora estabilidade

### 7.3 Latencia alvo
- Feedback visual do toque: <= 100 ms
- Navegacao entre telas: <= 200 ms percebido

### 7.4 Entrada de texto
- Evitar teclado on-screen longo em 240x320.
- Quando necessario: SSID/senha apenas em setup inicial; depois salvar credenciais.

---

## 8) Visualizacao de Dados

### 8.1 Sparklines por ativo
- Largura util: 72-120 px
- Pontos: 24-48
- Sem eixo para Home (economiza pixels)
- Mostrar ultimo ponto destacado

### 8.2 Grafico principal (Detalhe)
- Linha para preco no tempo (1 serie)
- Ate 2 series maximo no mesmo grafico
- Rotulos minimos: inicio/fim + max/min
- Grade leve (baixa opacidade)

### 8.3 Escalas
- Linear: padrao
- Log: apenas em periodos longos e variacoes muito amplas

### 8.4 Variacao diaria vs periodo
- Sempre explicitar periodo selecionado no cabecalho (`1D`, `1W`, `1M`).
- Nao misturar "var dia" com "var periodo" sem rotulo claro.

---

## 9) Estados do Sistema

Estados obrigatorios:
- Carregando inicial
- Sem Wi-Fi
- Erro API (`401`, `429`, timeout)
- Dados desatualizados (stale)
- Relogio/NTP fora
- Modo economia

Padrao visual recomendado:
- Banner discreto no topo + status detalhado no rodape
- Nunca apagar ultimo valor valido sem motivo: marque como stale

---

## 10) Performance e Renderizacao (ESP32 sem GPU dedicada)

## 10.1 Restricoes reais
- ESP32 classico: 520 KB SRAM on-chip (total do chip; nao tudo livre para UI).
- Framebuffer 240x320x16bpp ~= 153.6 KB.
- Double buffer full-screen ~= 307.2 KB (geralmente pesado quando Wi-Fi + JSON + UI coexistem).

### 10.2 Tecnicas anti-flicker
1. Dirty rectangles: redesenhe so regioes alteradas (valor, variacao, timestamp).
2. Redraw parcial por card: cada card em sprite pequeno e `pushSprite` local.
3. Evite `fillScreen()` a cada ciclo.
4. Atualizacao incremental: texto/numero muda, grafico muda menos vezes.
5. Double buffering parcial (sprite de faixa) quando full-screen nao cabe.
6. Desacople coleta de dados e desenho (threads/timers logicos separados).

### 10.3 Frequencia de atualizacao recomendada

| Tipo de dado | Janela recomendada |
|---|---|
| BTC/USD, USD/BRL | 5-10 s |
| IBOV / S&P 500 | 10-30 s |
| VIX / US10Y / macro | 30-60 s |
| Sparklines | 30-60 s |
| NTP sync | 1-6 h |
| UI touch refresh | 20-60 Hz so em area ativa |

Trade-off: atualizar mais rapido melhora "tempo real", mas eleva consumo, uso de CPU, risco de rate-limit e flicker.

---

## 11) Trade-offs importantes

### 11.1 Densidade x legibilidade
- Mais indicadores por tela = menor fonte e pior leitura de relance.
- Regra pratica: Home com 5-8 blocos informativos no maximo.

### 11.2 Animacao x performance
- Animacao curta de transicao melhora percepcao.
- Animacao continua em SPI TFT tende a degradar fluidez e pode gerar tearing/flicker.

### 11.3 Atualizacao rapida x consumo/rede
- 5 s e bom para crypto/FX.
- 1-2 s em Wi-Fi + HTTPS pode ser overkill para ESP32 sem beneficio visual proporcional.

---

## 12) Wireframes (Markdown/ASCII)

## 12.1 Home (visao geral, retrato 240x320)

```text
+--------------------------------------+ 320
|  12:41  WIFI OK   API OK   upd 8s    |
+--------------------------------------+
| BTC/USD                              |
|  66,928.89         +1.42%  ^         |
|  [ sparkline 1D.................. ]  |
+--------------------+-----------------+
| USD/BRL            | IBOV            |
| 5.2041   +0.31%    | 186,962  -0.12% |
+--------------------+-----------------+
| S&P 500            | VIX             |
| 7,012.4  +0.20%    | 20.6    +1.8%   |
+--------------------+-----------------+
| US10Y              | XAU/USD         |
| 4.28%   +0.03 pp   | 2,3xx   -0.4%   |
+--------------------+-----------------+
| Status: atualizado 12:41:08          |
+--------------------------------------+ 0
 0                                    240
```

## 12.2 Detalhe do ativo (ex.: BTC/USD)

```text
+--------------------------------------+
| < VOLTAR      BTC/USD      12:41:20  |
+--------------------------------------+
| 66,928.89 USD         +1.42%   ^      |
| High 67,210  Low 65,980  Vol 24h ... |
+--------------------------------------+
| [1D] [1W] [1M] [YTD]                 |
+--------------------------------------+
|                                      |
|          grafico principal           |
|      (linha + min/max marcados)     |
|                                      |
+--------------------------------------+
| Atualizado ha 6s | Fonte: API XYZ    |
+--------------------------------------+
```

## 12.3 Configuracoes

```text
+--------------------------------------+
| CONFIGURACOES                        |
+--------------------------------------+
| Wi-Fi                                |
| SSID: visitantes     [Reconectar]    |
| Estado: Conectado                    |
+--------------------------------------+
| API                                  |
| Endpoint: market provider            |
| Chave: ********        [Testar]      |
+--------------------------------------+
| Atualizacao                          |
| ( ) 5s  (x) 10s  ( ) 30s  ( ) 60s    |
+--------------------------------------+
| Sistema                              |
| NTP: OK   Hora: 12:41:22 [Sync]      |
| Brilho: [====----]                   |
+--------------------------------------+
```

---

## 13) Checklist de implementacao em hardware real

Legibilidade:
- [ ] Leitura do preco principal a 1 metro
- [ ] Contraste em ambiente claro e escuro
- [ ] Sem truncar sinal `+/-` e moeda

Toque:
- [ ] Alvos principais >= 40 px
- [ ] Debounce sem toque fantasma
- [ ] Feedback visual em < 100 ms

Dados:
- [ ] Falha de API nao apaga ultimo valor valido
- [ ] Status mostra causa exata (401/429/timeout)
- [ ] Timestamp/idade atualiza corretamente

Performance:
- [ ] Sem `fillScreen` continuo
- [ ] Redraw parcial por card/linha
- [ ] Sem flicker em 10 min de execucao continua

Estabilidade:
- [ ] Reconexao Wi-Fi automatica
- [ ] Memoria estavel (sem queda progressiva)
- [ ] Watchdog/restart seguro em erro persistente

Consumo:
- [ ] Modo economia reduz taxa de update e brilho
- [ ] Sem picos desnecessarios de CPU em idle

---

## 14) Notas praticas por biblioteca

### TFT_eSPI
- Use `Sprite` para composicao parcial e menos flicker.
- Prefira sprites por card/regiao (nao necessariamente full-screen).
- Em ESP32 sem PSRAM, controle agressivo de memoria.

### LovyanGFX
- Boa alternativa de performance e API ampla para ESP32.
- Estrategia parecida: desenho off-screen + push parcial.

### LVGL
- Configure draw buffer parcial (>= ~1/10 da tela e bom ponto inicial).
- Para UI mais complexa com multiplos estados, LVGL acelera manutencao.
- Use `flex/grid` para adaptar retrato/paisagem sem reescrever tudo.

---

## 15) Referencias (links + relevancia)

1. LVGL - Display interface
- Link: https://docs.lvgl.io/8.4/porting/display.html
- Relevancia: explica draw buffers, invalidação parcial e modos de buffering; base para anti-flicker.

2. LVGL - Rotation
- Link: https://docs.lvgl.io/master/main-modules/display/rotation.html
- Relevancia: como tratar 0/90/180/270 e adaptacao retrato/paisagem.

3. LVGL - Chart widget
- Link: https://docs.lvgl.io/master/widgets/chart.html
- Relevancia: ponto/serie/update mode (SHIFT/CIRCULAR), util para sparkline/grafico.

4. LVGL - Input device
- Link: https://docs.lvgl.io/9.3/details/main-modules/indev.html
- Relevancia: polling/event-driven e buffering de eventos de toque.

5. LVGL - Flex layout
- Link: https://docs.lvgl.io/master/common-widget-features/layouts/flex.html
- Relevancia: layout responsivo em telas pequenas.

6. LVGL - Position and Size (lv_dpx)
- Link: https://docs.lvgl.io/master/common-widget-features/coordinates.html
- Relevancia: escala por DPI e consistencia visual.

7. W3C WCAG 2.2 - Target Size (2.5.8)
- Link: https://www.w3.org/WAI/WCAG22/Understanding/target-size-minimum.html
- Relevancia: minimo de alvo interativo e excecoes.

8. W3C WCAG - Contrast minimum (1.4.3)
- Link: https://www.w3.org/WAI/WCAG22/Understanding/contrast-minimum.html
- Relevancia: contraste minimo para texto (4.5:1 / 3:1).

9. W3C WCAG - Non-text contrast (1.4.11)
- Link: https://www.w3.org/WAI/WCAG22/Understanding/non-text-contrast.html
- Relevancia: contraste para componentes graficos e estados de UI.

10. Android Developers (Material touch target reference)
- Link: https://developer.android.com/reference/kotlin/androidx/compose/material/package-summary
- Relevancia: recomendacao pratica de alvo touch 48dp.

11. TFT_eSPI (README)
- Link: https://github.com/Bodmer/TFT_eSPI
- Relevancia: Sprite para update sem flicker, limites praticos de RAM/sprite no ESP32.

12. Espressif - ESP32 Datasheet
- Link: https://documentation.espressif.com/esp32_datasheet_en.html
- Relevancia: limites de memoria (520KB SRAM) e restricoes de MCU.

13. U.S. Treasury - Interest Rate Statistics
- Link: https://home.treasury.gov/policy-issues/financing-the-government/interest-rate-statistics
- Relevancia: fonte oficial para taxas (ex.: 10Y) como indicador macro.

14. Cboe - VIX Volatility Products
- Link: https://www.cboe.com/tradable-products/vix
- Relevancia: definicao oficial do VIX e uso como medida de volatilidade esperada.

15. S&P DJI - S&P U.S. Indices Methodology
- Link: https://www.spglobal.com/spdji/en/methodology/article/sp-us-indices-methodology/
- Relevancia: base metodologica do S&P 500 como proxy de large caps EUA.

16. LVGL port for ESP32 (open-source)
- Link: https://github.com/lvgl/lv_port_esp32
- Relevancia: referencia de integracao real LVGL + ESP32 + display/touch.

17. Primer Design System - Data visualization
- Link: https://primer.style/product/ui-patterns/data-visualization/
- Relevancia: limites praticos de series/linhas, contraste e legibilidade para charts.

18. Edward Tufte - Sparkline theory and practice
- Link: https://www.edwardtufte.com/notebook/sparkline-theory-and-practice-edward-tufte/
- Relevancia: fundamento de sparklines para leitura rapida em pouco espaco.

---

## 16) O que e inferencia neste guia

As recomendacoes numericas de "quantos cards por tela", "frequencia por tipo de dado", e "tamanhos exatos de fonte para 240x320" sao inferencias de engenharia/UX feitas a partir das fontes acima + restricoes praticas de ESP32/TFT SPI.
