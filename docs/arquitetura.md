# Arquitetura

Firmware embarcado para a placa ES3C35P (ESP32-S3, tela 3,5" 320×480). Ele se conecta a um adaptador OBD2 por Bluetooth Low Energy, fala com o ELM327 e mostra na tela os PIDs que o veículo declara, códigos de falha e o VIN.

O pinout da placa está em [pinout.md](pinout.md). As escolhas de produto e os bugs já corrigidos estão em [decisoes.md](decisoes.md).

## Hardware usado

- MCU: ESP32-S3, flash de 16 MB, PSRAM octal de 8 MB.
- Tela: ST77922 em QSPI, 320×480. O touch capacitivo está no mesmo chip, I2C endereço `0x55`.
- Cartão: microSD em SDMMC de 4 bits, montado em `/sdcard`.
- Console: USB CDC do próprio chip (`115200`).

O codec de áudio ES8311 (alto-falante e microfone) não entra nesta versão.

## Camadas

A interface e o rádio não rodam na mesma task. A task `loop` do Arduino cuida do LVGL. Uma task FreeRTOS no núcleo 0 (`obd`) faz scan BLE, comandos AT e leitura OBD.

- **Tela** — [`src/bsp/display.cpp`](../src/bsp/display.cpp). LovyanGFX (biblioteca ES3C35P) desenha num sprite em PSRAM do tamanho da tela. O LVGL faz flush parcial nesse sprite. No último pedaço do frame o sprite inteiro vai para o painel com `pushSprite(0, 0)`. O touch vira um `lv_indev` de ponteiro.
- **Interface** — [`src/ui/app_ui.cpp`](../src/ui/app_ui.cpp). LVGL 9, tema escuro, cinco abas na barra inferior: Conectar, Painéis, PIDs, Falhas e Config. A aba Painéis agrupa por seção (Motor, Combustível, Emissões, etc.) em cartões com valores decodificados; PIDs mantém a lista completa. Textos em português, fontes DejaVu com Latin-1 (`src/fonts/`).
- **Estado** — [`include/app_state.h`](../include/app_state.h) e [`src/app_state.cpp`](../src/app_state.cpp). Um mutex guarda link, lista BLE, PIDs, DTCs, VIN, protocolo e flags de SD. A UI lê um `AppSnapshot` estático (a estrutura é grande demais para a pilha do `loop`).
- **BLE** — [`src/ble/obd_ble.cpp`](../src/ble/obd_ble.cpp). NimBLE faz scan, conexão e GATT. A UI só enfileira comandos (`ObdBleCommand`); a task `obd` executa.
- **ELM327** — [`src/obd/elm327.cpp`](../src/obd/elm327.cpp). Um comando AT por vez, espera o prompt `>`, timeouts de alguns segundos.
- **Sessão OBD** — [`src/obd/session.cpp`](../src/obd/session.cpp). Descobre PIDs do Mode 01 pelo bitmap, lê cada PID, Mode 03 (DTCs) e Mode 09 PID 02 (VIN).
- **Tabela** — [`src/obd/pid_table.cpp`](../src/obd/pid_table.cpp). Nome em português, unidade e fórmula dos PIDs mais comuns. PID sem entrada na tabela aparece em hexadecimal.
- **Persistência** — [`src/storage/nvs_prefs.cpp`](../src/storage/nvs_prefs.cpp) guarda o último adaptador, toggles de log e metadados de panic/boot. [`src/storage/sd_log.cpp`](../src/storage/sd_log.cpp) grava CSV OBD em `/sdcard/logs/session_*.csv` quando o toggle de PIDs está ligado. [`src/storage/app_log.cpp`](../src/storage/app_log.cpp) centraliza logs no Serial e, opcionalmente, `diag.log` (erros, boot e panic drenado após reinício).

## Fluxo de uma sessão

1. O usuário busca adaptadores. O scan BLE dura cerca de 10 segundos e devolve os dispositivos vistos, com prioridade para nomes e serviços típicos de OBD.
2. Ao tocar num item, o cliente conecta (endereço público e, se falhar, aleatório) e procura um perfil serial: NUS, FFE0/FFE1, FFF0/FFF1, ou FFF1 para escrita e FFF2 para notificação.
3. A inicialização AT zera o adaptador, desliga eco e cabeçalhos, deixa o protocolo em automático, aumenta o timeout da ECU e liga a formatação CAN. Em seguida lê a versão (`ATI`) e o protocolo (`ATDP` / `ATDPN`).
4. A descoberta manda `0100`, `0120`, `0140` e assim por diante até `01C0`. Cada resposta é um bitmap de 32 PIDs. A lista da tela é esse conjunto, até 128 entradas.
5. Um teste (`010C` e, se preciso, `0100`) indica se a ECU respondeu. Sem resposta o status pede para conferir a ignição.
6. O poll percorre a lista, um PID por vez, e atualiza o estado. A UI redesenha a cada 200 ms. DTCs são relidos com menos frequência. O VIN é lido uma vez na conexão.

## O que esta versão não faz

- Bluetooth clássico (SPP). Só BLE.
- CAN ligado direto nos GPIO livres da placa (45 e 46).
- PIDs de fabricante (Mode 22).
- Apagar códigos de falha.
- Gráficos, histórico na tela, áudio e aplicativo de celular.

A lista da Wikipedia de PIDs OBD-II é o catálogo do padrão. O carro só implementa o subconjunto que o bitmap do Mode 01 marca. Por isso a aba PIDs tem dezenas de linhas, não a tabela inteira da Wikipedia.

## Build

Ambiente PlatformIO `es3c35p` em [`platformio.ini`](../platformio.ini): PSRAM OPI, flash de 16 MB, USB CDC no boot, pilha do `loop` em 24 KB.

```bash
pio run -e es3c35p
pio run -e es3c35p -t upload
```

O upload substitui o firmware de demonstração que veio na placa. Quem quiser restaurá-lo precisa de um backup próprio da flash. Ver [pinout.md](pinout.md).

Para ver no serial as respostas cruas do ELM327, descomente `-DOBD_DEBUG` no `platformio.ini` e recompile. O monitor é `115200`.
