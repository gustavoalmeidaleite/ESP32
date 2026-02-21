# Dashboard Astronômico (ESP32 + TFT_eSPI) — Goiânia/GO

## 1) Resumo de design (TFT pequeno)
- Priorize 1 hero card (Lua) + cards compactos (Sol, Crepúsculos, Planetas, Eventos).
- Atualize relógio/rodapé por redraw parcial (1s) e evite `fillScreen()` contínuo.
- Use no máximo 2 pesos visuais de texto por card (label e valor).
- Horários sempre em `HH:MM` e alinhados em coluna para leitura rápida.
- Mostrar apenas 3 eventos na tela; lista completa só em rotação futura.
- Status de rede e idade do dado no rodapé para confiança operacional.
- Fallback local para eventos quando API não estiver disponível.

## 2) Padrões de layout pesquisados

### Layout A — Hero + faixas (escolhido)
- Header com MENU + título + relógio.
- Hero Lua (fase + iluminação + idade).
- Faixa Sol (nascer/pôr/duração).
- Card Crepúsculos (civil/naútico/astronômico).
- Card Planetas (5 status curtos).
- Card Eventos (3 itens).
- Vantagem: alta legibilidade em 320x240 com baixa carga de render.

### Layout B — Grid denso 2 colunas
- Cards menores para Lua/Sol/Crepúsculo/Planetas/Eventos simultâneos.
- Vantagem: maior densidade.
- Risco: texto espremido e pior leitura a distância.

### Layout C — Timeline central
- Linha do tempo noturna + blocos de apoio.
- Vantagem: narrativa temporal.
- Risco: custo de desenho maior e pouco espaço para metadados.

## 3) Fontes de dados e estratégia

### Fonte principal Sol/Crepúsculo
- API: Sunrise-Sunset
- Endpoint usado:
  - `https://api.sunrise-sunset.org/json?lat=-16.6869&lng=-49.2648&date=today&formatted=0&tzid=America/Sao_Paulo`
- Campos usados: `sunrise`, `sunset`, `day_length`, `civil_*`, `nautical_*`, `astronomical_*`.

### Fonte de planetas (status simples)
- API: Visible Planets
- Endpoint usado:
  - `https://api.visibleplanets.dev/v3?latitude=-16.6869&longitude=-49.2648&aboveHorizon=false`
- Campos usados: `name`, `altitude`, `azimuth`, `aboveHorizon`.
- Regra de classificação aplicada no firmware:
  - `VIS AGORA` (acima do horizonte com altitude útil)
  - `AMANHECER` (baixo no leste)
  - `ENTARDECER` (baixo no oeste)
  - `OFF`

### Lua
- Fase/iluminação por cálculo local (sem chave externa), com idade lunar em dias.

### Eventos
- `fetchEventsData()` com fallback local curado anual (3–5 eventos futuros) para robustez offline.

## 4) Arquitetura do módulo
- `syncTimeNTP()` equivalente no projeto: `ensureTimeSynced()` + `configTzTime("BRT3", ...)`
- `fetchAstronomyData()`:
  - busca Sol/Crepúsculos via Sunrise-Sunset
  - calcula fase/iluminação/idade da Lua
  - busca planetas via Visible Planets e classifica status
- `fetchEventsData()`:
  - fallback local curado
- `renderAstroScreen()`:
  - `drawAstroLayout()` (estático)
  - `renderAstroDynamic()` (parcial)
- `renderAstroHeaderClock()`:
  - parcial dentro de `renderAstroDynamic()` a cada 1s
- `drawStatusBar()`:
  - parcial com Wi‑Fi + idade do dado + erro

## 5) Frequências e robustez
- Relógio/UI leve: 1s.
- Astronomia: 6h (`ASTRO_FETCH_INTERVAL_MS`).
- Retry em falha: 5 min (`ASTRO_RETRY_FAIL_MS`).
- Estratégia stale: mantém último dado válido e mostra erro no rodapé.

## 6) Memória e performance (ESP32)
- `JsonDocument` local por requisição (evita manter buffers grandes globais).
- Render parcial com cache de strings (`lastAstro*`) para reduzir flicker.
- Sem animações contínuas, priorizando leitura e estabilidade.

## 7) Navegação
- Card 5 no menu: `ASTRO`.
- Novo estado: `SCREEN_ASTRO`.
- Voltar: toque em `MENU` no header.

## 8) Checklist de validação
- [ ] Hora correta em `America/Sao_Paulo`.
- [ ] Sequência de crepúsculos coerente (astronômico -> náutico -> civil -> nascer).
- [ ] `day_length` compatível com nascer/pôr.
- [ ] Rodapé indica stale quando sem atualização.
- [ ] Sem flicker perceptível no relógio/rodapé.
- [ ] Toque `MENU` responde sem delay.

## Referências
- Sunrise-Sunset API Documentation: https://sunrise-sunset.org/api
  - Relevância: horários solares e crepúsculos com `tzid`.
- Visible Planets API (GitHub): https://github.com/aaronvb/visible-planets-api
  - Relevância: altitude/azimute/aboveHorizon para status de planetas.
- API teste público Visible Planets (payload real): https://api.visibleplanets.dev/v3?latitude=-16.6869&longitude=-49.2648&aboveHorizon=false
  - Relevância: confirma campos usados no parser do ESP32.
- LVGL docs (flicker/performance em embedded UI): https://docs.lvgl.io/master/details/main-modules/display/refreshing.html
  - Relevância: boas práticas de redraw parcial aplicáveis ao TFT_eSPI.
- WCAG 2.2 Target Size (mínimos de alvo touch): https://www.w3.org/WAI/WCAG22/Understanding/target-size-minimum
  - Relevância: dimensionamento de áreas de toque em telas pequenas.
- WCAG Contrast Minimum: https://www.w3.org/WAI/WCAG22/Understanding/contrast-minimum
  - Relevância: contraste para legibilidade "always on".
- NASA Watch the Skies (eventos astronômicos de referência): https://www.nasa.gov/blogs/watch-the-skies/2026/01/16/most-notable-2026-astronomical-events-a-year-of-watching-the-skies/
  - Relevância: base para curadoria de eventos do ano.
- American Meteor Society Calendar: https://www.amsmeteors.org/meteor-showers/meteor-shower-calendar/
  - Relevância: datas de picos de chuvas de meteoros para fallback.
