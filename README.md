# CAN-Reader — Leitor OBD2 (ESP32-S3 3,5")

Firmware para a placa **ES3C35P** (320×480, ST77922): conecta a adaptadores **OBD2 BLE** (ELM327), lê PIDs, códigos de falha e VIN, com interface estilo celular em português.

## Documentação

- [Arquitetura](docs/arquitetura.md) — camadas, fluxo da sessão e limites desta versão
- [Decisões](docs/decisoes.md) — escolhas de produto, tela, BLE, OBD e os bugs já corrigidos
- [Pinout](docs/pinout.md) — GPIOs da ES3C35P, áudio e o aviso de que o upload apaga o demo de fábrica

## Build e flash

Requer o [PlatformIO](https://platformio.org/) (`pio` no `PATH`). A plataforma está fixada em `espressif32@8.0.0`.

```bash
pio run -e es3c35p
pio run -e es3c35p -t upload
```

## Uso

1. Ligue a ignição do veículo e pareie o adaptador OBD2 BLE se o fabricante exigir.
2. Na aba **Conectar**, toque em **Buscar adaptadores** e escolha o dongle na lista.
3. **Painéis** escolhe a seção (Motor, Combustível, Emissões, Sistema, Elétrico, Outros) e mostra cartões com valores já tratados.
4. **PIDs** lista todos os parâmetros suportados pelo veículo (inclusive os só em hexadecimal).
5. **Falhas** exibe DTCs e VIN quando disponível.
6. **Config**: **Gravar PIDs (CSV)** em `/sdcard/logs/session_*.csv`, **Log de erros** em `/sdcard/logs/diag.log` (boot, WARN/ERROR e último panic), e desconexão Bluetooth.

Adaptadores BLE ELM327 com **NUS** (Nordic UART), **FFE0/FFE1**, **FFF0/FFF1** (e **FFF1+FFF2** em alguns clones) são suportados.

## Referência OBD

- [OBD-II PIDs (Wikipedia)](https://en.wikipedia.org/wiki/OBD-II_PIDs)

## Licença

O firmware está sob a [MIT](LICENSE). Os glifos em `src/fonts/` vêm da DejaVu Sans; a licença dela está em [`src/fonts/LICENSE-DejaVu`](src/fonts/LICENSE-DejaVu).