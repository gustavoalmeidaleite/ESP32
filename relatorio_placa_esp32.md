# Relatorio de Identificacao da Placa ESP32

Data da coleta: 20/02/2026  
Diretorio: `c:\Users\freit\Documents\Esp32`

## 1. Resumo

A placa conectada ao computador foi acessada com sucesso pela porta serial `COM6`.  
O SoC identificado e `ESP32-D0WD-V3` com Wi-Fi e Bluetooth classicos, dual-core a 240 MHz, cristal de 40 MHz e flash externa de 4 MB.

## 2. Dados coletados por acesso direto ao hardware

Ferramenta utilizada: `python -m esptool` (v4.8.1)

Resultados:

- Porta serial ativa: `COM6`
- Ponte USB-serial detectada no Windows: `USB-SERIAL CH340 (COM6)`
- Chip: `ESP32-D0WD-V3 (revision v3.1)`
- Recursos do chip (reportados): `WiFi, BT, Dual Core, 240MHz`
- Cristal: `40MHz`
- Endereco MAC: `d4:e9:f4:b3:f1:80`
- Flash detectada: `4MB`
- Tensao da flash: `3.3V` (via strapping pin)

## 3. Observacoes visuais da placa (foto)

Com base na imagem enviada, foi possivel observar:

- Modulo RF com blindagem marcado como `ESP-32`
- Serigrafia da PCB com texto parecido com `ESP32-2432S028`
- Tela TFT integrada de `2.8"` com resolucao `240 x 320` (informacao tambem citada por voce)
- Slot para cartao `microSD`
- Duas interfaces USB visiveis (`USB-C` e `micro-USB`)
- Dois botoes na parte superior (tipicamente `BOOT` e `RESET`, sem confirmar funcao eletrica sem esquematico)
- Conectores JST/headers auxiliares para expansao

## 4. Interpretacao tecnica

- A placa aparenta ser da familia conhecida como `ESP32-2432S028` (muito comum em modulos com TFT 2.8").
- O sufixo citado por voce (`11BGN`) se refere ao padrao Wi-Fi 2.4 GHz (802.11 b/g/n), coerente com o ESP32.
- O texto `ISM 2.4G` e esperado para radio de 2.4 GHz (Wi-Fi/Bluetooth).
- `BT` observado no modulo corresponde a Bluetooth classico (BR/EDR) e BLE na familia ESP32; o `esptool` reporta explicitamente `BT`.

## 5. Limitacoes desta identificacao

- Nao foi identificado o fabricante exato da placa (marca comercial), apenas o SoC e caracteristicas tecnicas.
- Mapeamento completo de pinos da TFT/toque/backlight nao foi lido nesta etapa.
- Nao foi feita leitura de firmware atual nem dump de flash.

## 6. Proximos passos recomendados

1. Ler infos adicionais com `espefuse.py summary` para detalhes de eFuse.
2. Testar display e touch com firmware de exemplo (Arduino/ESP-IDF) para confirmar controlador da TFT.
3. Criar inventario de pinos reais da placa (GPIO x perifericos) a partir de teste pratico.

obrigado
