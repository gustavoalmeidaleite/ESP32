# Touch (ESP32-2432S028 / XPT2046) — calibração e boas práticas

Este projeto usa **touch resistivo** com controlador **XPT2046** (muito comum na família de placas `ESP32-2432S028` / “CYD”).

## Por que o toque falha sem calibração?

O XPT2046 não entrega “pixels”, e sim leituras **brutas** (`0..4095`) que variam por:

- tolerância do painel resistivo (cada unidade é um pouco diferente)
- rotação do display (`tft.setRotation(...)`)
- inversões/espelhamento dos eixos (dependendo do hardware e do layout)

Usar constantes fixas (ex.: `rawXMin/rawXMax`) tende a funcionar “mais ou menos” em uma placa e falhar em outra.

## O que o firmware faz agora

- No **primeiro boot** (ou quando não existe calibração salva), o firmware abre um **assistente de calibração**.
- Você toca **4 alvos** (cantos da tela).
- O firmware calcula uma **transformação afim** (3 pontos) e **valida** no 4º ponto.
- Se o erro ficar alto, ele pede para refazer automaticamente.
- O resultado é salvo no NVS via `Preferences` no namespace `touchmap`.
- Para reduzir “toques fantasmas” e leituras ruins, a leitura do touch:
  - exige **pressão mínima** (via `Z1/Z2`) — `TOUCH_Z_THRESHOLD`
  - faz **filtro robusto** (mediana + rejeição por instabilidade) — `TOUCH_RAW_SPREAD_MAX`
  - só dispara clique após um curto **tempo de estabilização do dedo** — `TOUCH_MIN_PRESS_MS`

No código, os pontos principais são:

- Leitura bruta/filtrada: `dashboard::hal::TouchController::readRaw(...)` (`lib/dashboard/src/hal/TouchController.cpp`)
- Aplicação do mapeamento: `dashboard::hal::TouchController::applyMap(...)` (`lib/dashboard/src/hal/TouchController.cpp`)
- Assistente de calibração: `dashboard::ui::UiController::touchCalibrateWizard(...)` (`lib/dashboard/src/ui/UiController.cpp`)
- Tela de diagnóstico: `dashboard::ui::UiController::drawTouchTestScreen(...)` / `renderTouchTestDynamic(...)` (`lib/dashboard/src/ui/UiController.cpp`)

## Como calibrar / recalibrar

### Primeira vez

Após gravar o firmware, o dispositivo deve mostrar a tela **“Calibrar touch”**.  
Siga os alvos **1/4 → 4/4** tocando no centro de cada mira.

### Recalibrar quando necessário

1. Na tela inicial, toque no card **“Feito com ChatGPT”** (com a engrenagem) para abrir **Configuração**
2. Toque em **“RECALIBRAR TOUCH”**
3. Siga os 4 alvos e aguarde a mensagem de OK

Se você não consegue abrir a Configuração por causa do toque “torto”, dá para **forçar a recalibração no boot**:

- reinicie a placa e mantenha o dedo pressionado na tela por ~1s durante a inicialização

Recalibre sempre que:

- trocar `tft.setRotation(...)`
- notar offset (botões “clicando” em outro lugar)
- trocar o hardware/painel

## Teste / diagnóstico rápido

Se você suspeitar que o problema é **mapeamento** (offset) ou **leitura instável**:

1. Abra **Configuração** (card “Feito com ChatGPT” com a engrenagem)
2. Toque em **“TESTE TOUCH”**
3. Encoste na tela: o firmware mostra:
   - `Raw` (leituras do XPT2046)
   - `Z` (pressão)
   - `Map` (coordenadas já mapeadas para pixels)
   - um **ponto** dentro do quadro (posição relativa do toque)

Para sair, toque em **“VOLTAR”** no topo.

## Boas práticas para botões “sempre clicáveis”

Touch resistivo **não é pixel-perfect**. Para evitar falhas de interação:

- Use **alvos grandes** (ideal: ~`44x44px` ou maiores).
- Evite botões colados (deixe espaçamento).
- Faça o hit-test pelo **retângulo inteiro** do botão, com **tolerância** (padding).
- Evite “clique no primeiro sample”: deixe um pequeno tempo para o touch **estabilizar** (o firmware já faz isso globalmente).

Este projeto usa `Rect` e recomenda `pointInRectPad(...)`:

```cpp
Rect btn = {8, 32, tft.width() - 16, 36};
// ...
if (pointInRectPad(touchX, touchY, btn, 6)) {
  // clique
}
```

Evite depender de “ponto central” de um card. Se o card existe na tela, trate **toda a área** como clicável.

## Troubleshooting

- **Nada responde ao toque:** verifique os pinos do touch (XPT2046) e o `PIN_TOUCH_IRQ`. Algumas revisões de placa mudam o pinout.
- **Toque funciona, mas está deslocado:** execute **RECALIBRAR TOUCH**.
- **Depois de recalibrar piora:** ao tocar nos alvos, toque o mais próximo do centro possível e segure por ~0,5s.

## Pinout (comum nessa família)

Na `ESP32-2432S028R` (muito comum), o touch **não compartilha** os pinos SPI do display. Um pinout típico é:

- `T_CLK` = `GPIO25`
- `T_CS` = `GPIO33`
- `T_DIN` = `GPIO32`
- `T_DO` = `GPIO39`
- `T_IRQ` = `GPIO36`

(Confirme na sua revisão de placa.)

## Referências (para consulta)

- ESPHome (calibração/transformações em touch resistivo): https://esphome.io/components/touchscreen/
- ESP-IDF / Espressif (calibração com 3 pontos + validação e uso de NVS): https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/peripherals/lcd/touch_panel.html
- Projetos/placas `ESP32-2432S028` (pinout e variantes): https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display
- Sunton 2.8" ESP32 + ILI9341 + XPT2046 (pinout/variações): https://esp3d.io/esp32_sunton.html
