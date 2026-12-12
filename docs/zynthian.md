# Roland XV no Zynthian

Trabalho em andamento: o emulador do XV-3080, do XV-5080 e do Fantom FA-76 como plugins LV2 no Zynthian (Raspberry
Pi, Linux arm64).  O código é escrito no Windows, vai pelo GitHub e é compilado no próprio Zynthian.

## O aparelho (levantado em 2026-12-12)

| item | valor |
|---|---|
| placa | Raspberry Pi 5 Model B Rev 1.1, 4 núcleos Cortex-A76, 8 GB |
| relógio | 2,4 GHz, governor `performance`, sem overclock |
| temperatura parado | 43 °C, sem throttling |
| sistema | Debian 12 (bookworm), aarch64, kernel 6.12 `rpi-2712`, páginas de 16 KB |
| Zynthian | Oram, `oram-2601.1` (ui, sys e webconf) |
| controles físicos | nenhum encoder: layout `TOUCH_ONLY`, só a tela de toque |
| áudio | `jackd -P 70 -s -S`, RPi DAC+, 48000 Hz, 128 amostras, 2 períodos |
| tempo de um bloco | 2,67 ms |
| compilação | gcc 12.2, cmake 3.25, LV2 1.18.11 já instalados |

## Como o zynthian-ui trata um plugin LV2

Lido no código do aparelho, `zyngine/zynthian_lv2.py`, `zynthian_engine_jalv.py`, `zynthian_engine.py` e
`zynthian_processor.py`.  Nada disso é editado: o plugin usa só o que está descrito aqui.

**Pastas varridas** (`LV2_PATH`): `/usr/lib/lv2`, `/usr/lib/aarch64-linux-gnu/lv2`, `/usr/local/lib/lv2`,
`/usr/local/lib/aarch64-linux-gnu/lv2`, `/zynthian/zynthian-plugins/lv2`, `/zynthian/zynthian-data/presets/lv2` e
`/zynthian/zynthian-my-data/presets/lv2`.  Os dados do usuário ficam em `/zynthian/zynthian-my-data` (com hífens).

**Catálogo**: `/zynthian/config/engine_config.json`, chave `JV/<nome do plugin>`.  Um plugin novo entra
**desabilitado**.  `zynthian_lv2.py engines` acrescenta os novos e gera a lista de presets deles;
`zynthian_lv2.py presets <URI>` refaz a lista de um só, em `/zynthian/config/jalv/presets_<nome>.json`.  O zynthian-ui
relê o catálogo quando a data do arquivo muda.  Um `lv2:InstrumentPlugin` cai em MIDI Synth / Synth.

**Hospedeiro**: um processo `jalv` por instância, comandado por texto (`preset URI`, `set ÍNDICE VALOR`).

**Páginas de controle**:

- as portas são agrupadas por `pg:group`, com quatro controles por página;
- a ordem vem de `lv2:displayPriority`, do maior para o menor; a do grupo vale 1 000 000 de vezes a da porta;
- um grupo de até quatro controles vira uma página com o nome do grupo; os maiores são numerados;
- antes delas, todo MIDI Synth ganha uma página "MIDI Controllers" só com a roda de modulação.  Vem do código do
  zynthian-ui e não dá para tirar pelo plugin;
- `lv2:scalePoint` (dois ou mais) vira lista com nomes; `lv2:toggled` vira off/on; `lv2:integer` anda de um em um;
  `pprop:trigger` é botão momentâneo; `pprop:notOnGUI` esconde a porta;
- os nomes dos scalePoints são ordenados pelo valor.

**Presets**: bancos `pset:Bank` com `rdfs:label` e presets ligados por `pset:bank`.  Bancos e presets aparecem em ordem
**alfabética** do nome, então os números precisam de zeros à esquerda.  O que o nome do preset tem no começo igual ao
do banco é cortado na tela.

**Snapshots**: guardam o preset escolhido e o valor de cada porta de controle.  **O State LV2 não é guardado.**  Por
isso a nvram (patches USER e ajustes do aparelho) tem que ser gravada pelo próprio plugin em arquivo.

**Atualização**: o script de atualização do Zynthian não apaga bundles de terceiros das pastas acima; só mexe em
alguns nomes conhecidos.  Falta confirmar com uma atualização de verdade (Fase 6).

**VNC**: os dois servidores do aparelho estão ativos (Fase 5).

## ROMs

Pasta de cada modelo: `/zynthian/zynthian-my-data/files/roland-xv/<modelo>/` (`xv3080`, `xv5080`, `fantom`).  Os
arquivos são reconhecidos pelo conteúdo; a lista está em [roms.md](roms.md).  Nenhuma ROM vai para este repositório.
