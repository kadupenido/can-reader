# Decisões

Registro do que foi escolhido até aqui e do motivo. A arquitetura correspondente está em [arquitetura.md](arquitetura.md).

## Produto

### Adaptador BLE, não Bluetooth clássico

Contexto: o leitor fala com um dongle OBD2. No mercado há ELM327 em Bluetooth clássico (perfil SPP, como um celular antigo) e em BLE 4 ou mais novo.

Escolha: só BLE, com o ESP32 como cliente GATT.

Consequência: um adaptador que o celular lista mas que só anuncia SPP não aparece no scan. O aparelho testado neste projeto anuncia o serviço `FFF0`.

### O que ler do carro

Contexto: a Wikipedia lista dezenas de PIDs padronizados; nem todo ECU implementa todos, e uma tela de 320×480 não comporta um painel com tudo ao mesmo tempo.

Escolha: descobrir o que o carro responde no Mode 01, mostrar valores decodificados em cartões por seção (aba Painéis) e manter a lista completa na aba PIDs. Incluir códigos de falha (Mode 03) e VIN (Mode 09 PID 02). Não apagar DTCs nesta versão.

Consequência: a lista é a do veículo, não a da Wikipedia. PID sem fórmula conhecida aparece em hexadecimal.

### Interface

Contexto: a tela é portrait 320×480, com toque, e o uso é no carro.

Escolha: visual de aplicativo de celular, tema escuro, textos em português, barra de abas embaixo (Conectar, Painéis, PIDs, Falhas, Config).

Consequência: cinco superfícies fixas. Não há fluxo só de assistente nem gauges como tela principal.

### O que guardar

Contexto: religar o leitor no mesmo dongle e, se quiser, levar um registro para fora.

Escolha: NVS com nome e endereço do último adaptador e com interruptores de log separados (CSV de PIDs e diagnóstico de erros). CSV por sessão em `/sdcard/logs/` quando o toggle de PIDs está ligado; `diag.log` quando o toggle de erros está ligado.

Consequência: o áudio da placa (ES8311) ficou de fora. Não há histórico desenhado na tela.

### Log de erros e panic

Contexto: falhas BLE/ELM apareciam só na tela e no USB serial; crash não deixava rastro no cartão.

Escolha: módulo `app_log` (Serial + `diag.log`), panic gravado em RAM RTC no handler do Arduino e copiado para NVS no boot seguinte antes de ir para o SD. Não escrever no SD dentro do panic (SDMMC não é seguro nesse contexto).

Consequência: após um travamento, o próximo boot com log de erros ligado deve mostrar linha `PANIC` em `diag.log`; desligar a alimentação pode apagar o stamp RTC, mas `esp_reset_reason()` ainda registra o tipo de reset.

## Placa e tela

### Perfil de build da ES3C35P

Contexto: o repositório começou no template `esp32-s3-devkitm-1` sem PSRAM octal. A placa real tem 16 MB de flash e 8 MB de PSRAM OPI. PSRAM no modo errado devolve lixo nos sprites.

Escolha: ambiente `es3c35p` com `qio_opi`, flash de 16 MB, partição `default_16MB.csv`, USB CDC no boot, e a biblioteca `jasonbolbach/ES3C35P` por cima do LovyanGFX. O `board` ficou `esp32-s3-devkitm-1`, mais próximo do módulo com PSRAM do que o DevKitC sem PSRAM.

Consequência: um upload apaga o demo de fábrica. Quem quiser restaurá-lo precisa de um backup próprio da flash, feito antes do primeiro upload. Ver [pinout.md](pinout.md).

### Sprite em tela cheia

Contexto: o ST77922 escreve colunas em pares. Texto ou retângulo ímpar direto no painel sai corrompido. A biblioteca pede desenho num sprite e `pushSprite` em x par e largura par.

Escolha: o LVGL escreve no sprite; `pushSprite(0, 0)` só no último flush do frame (`lv_display_flush_is_last`). Rotação 0 e cor de 16 bits, como no exemplo da placa.

Consequência: sem o `pushSprite` a luz de fundo acende e a imagem não aparece, porque o LVGL só preenchia a RAM.

### Tick e toque do LVGL

Contexto: a primeira imagem apareceu, mas a tela não reagia ao toque.

Escolha: `lv_tick_inc` a cada volta do `loop`, `lv_timer_handler` com a espera que ele devolve, input ligado ao display, e a última coordenada repetida no soltar (o LVGL precisa dela para fechar o clique). Rótulos dentro do botão não são clicáveis; o evento sobe para o botão. A aba Conectar usa coluna flex em vez de posições absolutas que se sobrepunham.

Consequência: a task BLE sobe cerca de 300 ms depois da UI, e o cartão SD é montado depois da primeira tela, para não atrasar o primeiro frame.

### Fonte com acentos

Contexto: a Montserrat embutida no LVGL cobre ASCII e o grau, não `ç`, `ã` nem `ó`. "código" virava caractere inválido.

Escolha: DejaVu Sans gerada com `lv_font_conv` para U+0020–U+007F, Latin-1 (U+00A0–U+00FF) e travessões, nos tamanhos 12, 14 e 18 (`src/fonts/`). Ela é a fonte padrão da tela. A licença da DejaVu está em `src/fonts/LICENSE-DejaVu`. Os glifos do Font Awesome (ícone de Bluetooth na lista) saíram, porque não estão nessa fonte.

Consequência: para incluir outro caractere é preciso regerar os três `.c`.

## Bluetooth

### Scan que realmente espera

Contexto: a lista vinha vazia mesmo com o dongle visível no celular.

Escolha: `NimBLEScan::getResults(10000)`, que bloqueia até o fim do scan. `start()` só dispara o rádio e retorna na hora; ler os resultados em seguida via a lista vazia. O scan é ativo, sem filtro de duplicata, cerca de 10 segundos. A UI pede para desligar o Bluetooth do celular, porque um dongle já conectado lá muitas vezes não aceita o ESP.

Consequência: a busca trava a task OBD por ~10 s. A interface continua no núcleo do `loop`.

### Mostrar todo BLE, não só o nome "OBD"

Contexto: o filtro inicial exigia "OBD", "ELM" ou o UUID NUS/FFE0 no anúncio. Vários dongles usam outro nome ou não anunciam o serviço.

Escolha: listar o que o scan viu (até 20), ordenando por nome sugestivo, RSSI e presença de NUS, FFE0 ou FFF0 no anúncio. Guardar o tipo de endereço (público ou aleatório) e tentar o outro tipo se a conexão falhar.

Consequência: entram também telefone, relógio e outros BLE próximos. O usuário escolhe o adaptador na lista.

### Perfil GATT do dongle testado

Contexto: a conexão abria e a mensagem era "serviço GATT OBD não encontrado". O firmware só conhecia Nordic UART (`6E400001`) e o serial `FFE0`/`FFE1`. O adaptador deste carro expõe `FFF0`.

Escolha: tentar, nesta ordem, NUS, FFE0 com FFE1 (a mesma característica escreve e notifica), FFF0 com FFF1 no mesmo papel, e por último FFF1 para escrita e FFF2 para recepção. Assinar notify; se a característica só tiver indicate, assinar indicate. Escrever com resposta se `canWrite()`, senão sem resposta. O serial imprime qual perfil ficou ativo.

Consequência: pareamento com PIN (`1234` / `0000`) ainda não existe. Se o dongle só liberar a UART depois do bond, a descoberta GATT continua falhando.

## OBD e ISO 15765-4

### Cabeçalhos CAN e ECU do motor

Contexto: em ISO 15765-4 o ELM327 costuma listar várias ECUs na mesma resposta (`7E8 … 41 …` na mesma linha ou em linhas seguidas). Com cabeçalhos desligados (`ATH0`) e um parser que colava nibbles através do espaço (`7E8` virava `7E 80`), a leitura quebrava; desligar o cabeçalho e cortar no primeiro `41` ainda misturava quadros de outro módulo no buffer de um PID.

Escolha: init com `ATH1`. O payload mantém quebra de linha; cada linha vira tokens hex (o token `7E8` não vira dois bytes). No `0100`, trava o cabeçalho da linha cujo bitmap de PIDs tem mais bits setados (normalmente a ECU do motor). Leituras seguintes ignoram as outras linhas. O dado de um PID para no próximo `41` ou `7F` na mesma linha. Se a resposta vier sem cabeçalho, cai no modo antigo por bytes. Comandos: `ATZ`, `ATE0`, `ATL0`, `ATH1`, `ATSP0`, `ATST64`, `ATCAF1`; se `0100` falhar, `ATSP6`.

Consequência: bitmap e poll usam só a ECU escolhida. Há pausa de cerca de 35 ms depois de cada escrita BLE antes de esperar o `>`, porque alguns módulos FFF0 fragmentam a notificação.

### Descoberta pelo bitmap, não pela Wikipedia

Contexto: varrer os 256 PIDs um a um no ELM327 é lento, e a Wikipedia não é a lista do carro.

Escolha: ler os bitmaps `00`, `20`, `40`, `60`, `80`, `A0` e `C0` e parar quando um bloco alto vier vazio. A UI lista todos os bits ligados, até 128. A tabela local cobre os PIDs Mode 01 mais usados (nome, unidade, fórmula A/B). Os outros saem em hex. Se nenhum bitmap responder, a sessão usa uma lista mínima (RPM, velocidade, temperaturas, carga, MAP, MAF, borboleta) e a Config avisa que a descoberta caiu no padrão.

Consequência: um Fiat ou VW com 30 PIDs não vai mostrar os 100 da Wikipedia. Isso é o ECU, não um filtro da tela. Mode 22 continua de fora.

### Não fingir que a ECU respondeu

Contexto: o adaptador pode conectar e o init AT passar mesmo com a ignição desligada. A UI dizia "lendo dados" com tudo vazio.

Escolha: depois da descoberta, um probe de `010C` e, se falhar, de `0100`. O estado guarda se a ECU respondeu, o texto do protocolo e a última resposta crua, visíveis na aba Config.

Consequência: "Adaptador OK / ECU sem resposta" é o caminho quando o dongle está no BLE mas o carro não está em ignição.

## Estabilidade

### Pilha do loop

Contexto: logo após "LCD 320×480 pronto" o ESP32 reiniciava com stack canary em `loopTask`. O backtrace caía em `appUiTick`. `AppSnapshot` com 128 `PidReading` ocupa cerca de 8 KB e estava na pilha do `loop`, que por padrão é dessa ordem.

Escolha: o snapshot usado pela UI é `static`. `ARDUINO_LOOP_STACK_SIZE` ficou em 16384.

Consequência: o BSS cresce um pouco; o boot deixa de reiniciar só por copiar o estado.

### UI pesada ao ficar Ready

Contexto: ao conectar e passar o ELM327, o link ficava `Ready` com dezenas de PIDs. O `loopTask` voltava a estourar a pilha: `appUiTick` montava muitos widgets LVGL no mesmo tick dentro do `lv_timer_handler`.

Escolha: Painéis e lista de PIDs leem só o `AppSnapshot` (sem `g_app.getPid` no meio do tick). Cartões da seção ativa e linhas da tabela PIDs são montados em fatias (~4 e ~10 itens por tick, ~200 ms). `ARDUINO_LOOP_STACK_SIZE` subiu para 24576.

Consequência: Painéis e PIDs preenchem aos poucos após a conexão; o pico de pilha na transição para `Ready` cai bastante.

## Fora desta versão

Bluetooth clássico, CAN nos GPIO 45 e 46, Mode 22, apagar DTCs, gráficos, áudio e um aplicativo companheiro no celular. Qualquer um desses muda o desenho acima e deve entrar como decisão nova neste arquivo.
