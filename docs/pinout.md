# Pinout da placa ESP32-S3 3,5"

Lido da flash do dispositivo conectado em 5 de dezembro de 2026. A flash tem 16 MB, sem criptografia. O chip é um ESP32-S3 revisão v0.2 com 8 MB de PSRAM interna. O console é o USB do próprio chip (`/dev/ttyACM0`), não um UART externo.

O firmware de fábrica é o teste da placa de 3,5" com controlador **ST77922** (QSPI), touch no mesmo chip, codec **ES8311** e cartão em SDMMC de 4 bits. A tela é **320×480**. O painel usa modo quad, comando de 32 bits, parâmetro de 8 bits e pede clock de pixel de 80 MHz no SPI2.

## Pinos

| Função | GPIO | Uso no firmware |
|---|---|---|
| LCD CS | 10 | QSPI, ativo em nível baixo |
| LCD CLK | 12 | SPI2 |
| LCD D0 | 11 | QSPI |
| LCD D1 | 13 | QSPI |
| LCD D2 | 14 | QSPI |
| LCD D3 | 9 | QSPI |
| LCD DC | — | não existe nesse painel |
| LCD reset | EN | compartilhado com o reset do chip |
| Backlight | 41 | LEDC, 5 kHz, 10 bits, acende com duty alto |
| Tearing (TE) | 42 | interrupção do painel |
| Touch SDA | 38 | I2C 0, mesmo barramento do codec |
| Touch SCL | 39 | I2C 0 |
| Touch endereço | 0x55 | RST no GPIO 48, INT no GPIO 47 |
| Codec ES8311 | 0x18 | I2C a 400 kHz |
| I2S MCLK | 17 | clock do codec |
| I2S BCLK | 18 | bit clock |
| I2S WS | 21 | word select / LRCLK |
| Saída de áudio (I2S DOUT) | 15 | amostras do ESP para o DAC do ES8311, que alimenta o alto-falante |
| Entrada do microfone (I2S DIN) | 16 | amostras do ADC do ES8311 para o ESP |
| microSD CLK | 5 | SDMMC 4 bits, montado em `/sdcard` |
| microSD CMD | 4 | |
| microSD D0 | 6 | |
| microSD D1 | 7 | |
| microSD D2 | 2 | |
| microSD D3 | 3 | também é pino de strap |
| LED RGB | 40 | o teste de tecla/LED acende esse pino |
| Botão BOOT | 0 | o teste pede para pressionar BOOT |
| UART0 TX | 43 | o demo não remapeia |
| UART0 RX | 44 | o log de fábrica sai pelo USB |

## Áudio

O alto-falante e o microfone são analógicos no ES8311. O ESP só vê I2S.

Para tocar som, escreva amostras no GPIO 15 (DOUT). O DAC do codec converte e manda para o alto-falante. O teste de fábrica pede para ligar o speaker antes dessa etapa.

Para gravar, leia amostras no GPIO 16 (DIN). O microfone entra no ADC do codec e o codec devolve o áudio por esse pino. O teste seguinte é o de microfone (`i2s_echo`).

MCLK, BCLK e WS (GPIO 17, 18 e 21) são os mesmos para os dois sentidos. O codec está no endereço I2C `0x18`, no barramento GPIO 38/39, a 400 kHz. A configuração gravada no firmware usa 16 bits por amostra.

GPIO 45 e 46 não são usados por esse firmware. Na placa eles saem no conector livre.

## Pinos indisponíveis

GPIO 26 a 37 ficam dentro do pacote, na flash e na PSRAM octal. Não servem para display, SD nem expansão.

## Demo de fábrica

Um upload pelo PlatformIO substitui o firmware de demonstração que veio na placa. Quem quiser restaurar esse demo precisa de um backup próprio da flash, feito antes do primeiro upload. Esse backup não faz parte deste repositório.
