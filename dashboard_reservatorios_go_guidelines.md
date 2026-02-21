# Dashboard RESERVATORIOS (GO) - ESP32 + TFT_eSPI

## Resumo executivo
- Tela operacional para agua de consumo com foco em reservatorios relevantes de GO.
- Tema 100% verde (fundo preto + texto/bordas verdes).
- Sem dependencia de scraping fragil para dados principais.
- Dado principal: `val_volumeutilcon` (volume util %) da base diaria oficial do ONS.
- Fallback: se volume util nao vier, usa nivel montante (`val_nivelmontante`).
- Campo de abastecimento/captacao: "sem status publico" quando nao houver feed aberto confiavel.

## Pesquisa e fontes oficiais

## 1) ONS - Dados Hidrologicos por Reservatorio (base diaria)
- Link do dataset: https://dados.ons.org.br/dataset/dados-hidrologicos-res
- Arquivo usado no firmware (ano corrente):
  - `https://ons-aws-prod-opendata.s3.amazonaws.com/dataset/dados_hidrologicos_di/DADOS_HIDROLOGICOS_RES_2026.csv`
- Campos usados:
  - `id_reservatorio`, `nom_reservatorio`, `din_instante`, `val_nivelmontante`, `val_volumeutilcon`
- Frequencia publicada (ONS): atualizacoes diarias em janelas do dia.
- Confiabilidade: alta (fonte oficial ONS, formato CSV aberto).

## 2) ONS - Cadastro de reservatorios
- Dataset: https://dados.ons.org.br/dataset/reservatorio
- Arquivo usado para selecao e metadados:
  - `https://ons-aws-prod-opendata.s3.amazonaws.com/dataset/reservatorio/RESERVATORIOS.csv`
- Campos usados para curadoria:
  - `id_reservatorio`, `nom_reservatorio`, `nom_bacia`, `nom_rio`, `val_latitude`, `val_longitude`
- Uso: identificar reservatorios relevantes na area de GO e arredores de abastecimento regional.

## 3) ANA SAR (referencia operacional)
- SAR Home: https://www.ana.gov.br/sar/
- Modulo SIN (referencia de operacao): https://www.ana.gov.br/sar0/MedicaoSin
- Uso no projeto:
  - referencia secundaria para validacao operacional e nomenclatura
  - nao usado como fonte primaria da tela por limitar API simples para MCU sem scraping

## 4) Abastecimento/captacao (status)
- Fontes institucionais de comunicacao (site/app/atendimento) da concessionaria:
  - https://www.saneago.com.br/
- Situacao atual da pesquisa:
  - nao foi identificado endpoint JSON/CSV publico estavel para status operacional por sistema de abastecimento em GO.
- Decisao de produto:
  - exibir `SEM PUBLICO` + `sem status publico` sem quebrar a UI.

## Lista priorizada (GO) para monitorar
Base oficial: ONS (`id_reservatorio`)

1. `TOSMES` - Serra da Mesa
- Bacia/Rio: Tocantins / Tocantins
- Metrica: volume util (%) e nivel (m)
- Fonte: ONS diaria

2. `PRITUM` - Itumbiara
- Bacia/Rio: Paranaiba / Paranaiba
- Metrica: volume util (%) e nivel (m)
- Fonte: ONS diaria

3. `PRSSIM` - Sao Simao
- Bacia/Rio: Paranaiba / Paranaiba
- Metrica: volume util (%) e nivel (m)
- Fonte: ONS diaria

4. `PNUCB4` - Corumba 4
- Bacia/Rio: Paranaiba / Corumba
- Metrica: volume util (%) e nivel (m)
- Fonte: ONS diaria

5. `PNUCB3` - Corumba 3
- Bacia/Rio: Paranaiba / Corumba
- Metrica: volume util (%) e nivel (m)
- Fonte: ONS diaria

6. `COCORU` - Corumba
- Bacia/Rio: Paranaiba / Corumba
- Metrica: volume util (%) e nivel (m)
- Fonte: ONS diaria

7. `PNUSBL` - Batalha
- Bacia/Rio: Paranaiba / Sao Marcos
- Metrica: volume util (%) e nivel (m)
- Fonte: ONS diaria

8. `PRCDOU` - Cachoeira Dourada
- Bacia/Rio: Paranaiba / Paranaiba
- Metrica: volume util (%) e nivel (m)
- Fonte: ONS diaria

## Layouts propostos

## Layout A (recomendado) - Hero + lista operacional
- Header: `MENU  RESERVATORIOS-GO`
- Hero: media volume util, contagem OK/atencao/critico, idade do dado
- Lista compacta: reservatorio + metrica + tendencia + data + status de abastecimento
- Footer: fonte/erro
- Vantagem: leitura rapida e baixa carga de render

## Layout B - Cards por reservatorio
- Grid de 2 colunas com mini cards
- Mais estetico, mas pior para texto longo e diagnostico

## Escolha
- Layout A, por legibilidade e estabilidade em 320x240.

## Arquitetura implementada

## Structs
- `TrendBuffer`
- `ReservatorioItem`
- metricas globais de tela:
  - `gReserv[]`, `gReservCount`, `gReservLastOkMs`, `gReservLastErr`

## Funcoes
- `fetchReservatoriosData()`
- `parseReservatoriosPayloadLine()`
- `updateReservatorioTrend()`
- `drawReservatoriosFull()` / `renderReservatoriosFull()`
- `renderReservatoriosPartial()`

## Navegacao
- Novo estado: `SCREEN_RESERVATORIOS`
- Entrada: Card 7 (label `RESERV`)
- Saida: toque em `MENU`

## Atualizacao e fallback
- Atualizacao de dados: 30 min (`RES_FETCH_INTERVAL_MS`)
- Retry em falha: 5 min (`RES_RETRY_FAIL_MS`)
- Se falhar:
  - mantem ultimo dado valido em RAM
  - sinaliza erro no rodape
- Tendencia:
  - buffer circular (ate 16 pontos)
  - seta `^`, `v`, `->` por delta recente

## Checklist de validacao
- [ ] Unidade correta (volume util em `%`, nivel em `m`)
- [ ] Timezone local coerente no carimbo exibido
- [ ] Fluxo offline: manter ultimo valor e mostrar stale/erro
- [ ] Sem flicker perceptivel (redraw parcial)
- [ ] Touch MENU responsivo
- [ ] Fonte exibida corretamente (`ONS`)

## Limites conhecidos
- Status de abastecimento/captacao em GO ainda sem endpoint aberto/estavel identificado para ingestao direta no ESP32 sem scraping.
- O CSV anual do ONS e lido em streaming (sem carregar inteiro em RAM), porem depende de conectividade e latencia externa.
