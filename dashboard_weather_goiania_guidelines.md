# Weather Dashboard (ESP32 + TFT 2.8" 320x240) - Pesquisa e Arquitetura

## 1) Objetivo
Tela de clima de Goiânia/GO com foco em leitura rápida (glanceable), abrindo pelo **Card 3 (Clima)** da tela inicial.

Conteúdo obrigatório implementado/recomendado:
- Temperatura atual e condição
- Sensação térmica
- Umidade
- Vento (km/h + direção)
- Chuva (probabilidade + precipitação)
- UV
- Pressão
- Nascer/pôr do sol
- Fase da lua + iluminação
- Data/hora/dia da semana (pt-BR)
- Status de atualização e erro com cache/stale

## 2) Padrões de layout pesquisados (2 propostas)

### Layout A - Hero + Grid + Rodapé inteligente (escolhido)
- Header compacto: `MENU | Goiânia | dia/data/hora`
- Hero card: temperatura grande + condição + sensação + ícone
- Grid 2x3 de métricas: umidade, vento, chuva, pressão, UV, precipitação
- Linha inferior: previsão curta (12h), sol, lua
- Footer: Wi-Fi + "Atualizado há X min" ou erro

Prós:
- Excelente leitura rápida em TFT pequeno
- Fácil redraw parcial (menos flicker)
- Mantém consistência visual com cards

Contras:
- Menos espaço para gráfico detalhado

### Layout B - Abas (Agora / Horas / Astronomia)
- Aba 1: condições atuais
- Aba 2: 12h/3 dias
- Aba 3: lua + sol + status

Prós:
- Mais profundidade de informação
- Menor densidade por tela

Contras:
- Mais toques para acessar tudo
- Mais estados e risco de regressão no touch

**Decisão:** Layout A para estabilidade + velocidade + menor complexidade embarcada.

## 3) Tipografia, espaçamento e hierarquia (tela pequena)
- Grid base: 4 px
- Margens externas: 8 px
- Gap entre cards: 6 px
- Header/Footer: 24 px / 10-12 px
- Temperatura hero: fonte 2
- Labels de card: fonte 1 (dim)
- Valores de card: fonte 1 (forte)
- Alvo touch mínimo recomendado: ~44 px (adotado no projeto)

## 4) APIs escolhidas e campos

## Clima (sem chave): Open-Meteo
Endpoint:
- `https://api.open-meteo.com/v1/forecast`

Parâmetros usados:
- `latitude=-16.6869`
- `longitude=-49.2648`
- `timezone=America/Sao_Paulo`
- `current=temperature_2m,apparent_temperature,relative_humidity_2m,precipitation,rain,weather_code,surface_pressure,wind_speed_10m,wind_direction_10m,uv_index`
- `hourly=temperature_2m,precipitation_probability`
- `daily=sunrise,sunset`
- `forecast_days=3`

Campos lidos:
- `current.temperature_2m`, `apparent_temperature`, `relative_humidity_2m`
- `wind_speed_10m`, `wind_direction_10m`
- `precipitation`, `uv_index`, `surface_pressure`, `weather_code`
- `hourly.time`, `hourly.temperature_2m`, `hourly.precipitation_probability`
- `daily.sunrise`, `daily.sunset`

Unidades:
- Temperatura: °C
- Vento: km/h
- Pressão: hPa
- Precipitação: mm
- Chuva: %

## Lua
Opção implementada:
- Cálculo local aproximado (idade sinódica) para fase + iluminação %.

Opção alternativa (com chave):
- OpenWeather One Call (`daily.moon_phase`) com API key.

## Hora e fuso
- NTP: `pool.ntp.org`, `time.nist.gov`
- `configTzTime(...)` com regra de São Paulo
- Render do relógio a cada 1s (sem redesenhar toda a tela)

## 5) Robustez e atualização
- Wi-Fi com reconexão automática
- Clima: a cada 15 min (ajustável 10-30 min)
- Hora: 1s (apenas área do relógio)
- Cache do último dado válido
- Em falha de API: mantém valor anterior + mostra erro no footer
- Status stale quando idade do dado fica alta

## 6) Navegação e estados
- `SCREEN_MENU` (home)
- `SCREEN_FINANCE`
- `SCREEN_CHART`
- `SCREEN_WEATHER`

Fluxo:
- Toque no **Card 3 (Clima)** abre `SCREEN_WEATHER`
- Toque em `MENU` no header do clima volta ao home

## 7) Arquitetura de código recomendada
Separar por responsabilidade:
- `connectWifi()` / `ensureTimeSynced()`
- `fetchWeatherGoiania(...)` (rede + parse)
- `drawWeatherLayout()` (estrutura fixa)
- `renderWeatherDynamic()` (dados dinâmicos)
- `handleWeatherTouch(...)`

Padrão de render:
- Layout estático desenhado 1 vez
- Atualização apenas de blocos alterados
- Evitar `fillScreen()` frequente

## 8) Observações de memória/performance
- `ArduinoJson v7` com `JsonDocument`
- JSON de clima pode passar de alguns KB; evitar cópias desnecessárias
- Evitar redraw total para reduzir flicker
- Se precisar evoluir:
  - usar `TFT_eSPI` sprite para regiões específicas
  - reduzir frequência de redraw para áreas estáticas

## 9) Referências (links + relevância)
1. Open-Meteo - Weather Forecast API
   - https://open-meteo.com/en/docs
   - Relevância: endpoint sem chave, campos de current/hourly/daily e timezone.

2. Open-Meteo - WMO Weather interpretation codes
   - https://open-meteo.com/en/docs#weathervariables
   - Relevância: mapear `weather_code` para condição textual/ícone.

3. Arduino-ESP32 time API (`configTime`/`configTzTime`)
   - https://docs.espressif.com/projects/arduino-esp32/en/latest/api/time.html
   - Relevância: sincronização NTP e timezone no ESP32.

4. TFT_eSPI (Bodmer)
   - https://github.com/Bodmer/TFT_eSPI
   - Relevância: biblioteca de renderização e práticas de performance em TFT.

5. LVGL - Performance
   - https://docs.lvgl.io/master/details/main-modules/display/refreshing.html
   - Relevância: princípios de refresh parcial aplicáveis mesmo fora do LVGL.

6. Material Design - Touch targets
   - https://m3.material.io/foundations/interaction/states/overview
   - Relevância: orientação de alvos touch consistentes para usabilidade.

7. WCAG contrast minimum
   - https://www.w3.org/WAI/WCAG22/Understanding/contrast-minimum
   - Relevância: contraste mínimo para legibilidade.

8. OpenWeather One Call (moon_phase, alternativa com API key)
   - https://openweathermap.org/api/one-call-3
   - Relevância: fallback quando precisar fase da lua por API pronta.
