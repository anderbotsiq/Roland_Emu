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

## Fase 1: o XV-3080 cabe? (medido em 2026-12-12)

**Não no pior caso, como está.**  O critério é 60% de um núcleo (fator 1,7 sobre o tempo real); com as 128 vozes
tocando, o XV-3080 toma de 71% a 81%.  O XV-5080 e o Fantom não foram medidos: faltam as ROMs.

Build `-O3 -mcpu=native`, 2,4 GHz, sem throttling, até 60 °C (67 °C compilando), blocos de 128 amostras a 48 kHz
(2667 µs) pelo mesmo resampler dos plugins, com o zynthian-ui e o jackd rodando.  Boot do aparelho: 3 s.

| teste | vozes (média) | núcleo | fator | bloco mediano | pior bloco | blocos atrasados |
|---|---|---|---|---|---|---|
| leve: um patch | 3 | 23% | 4,3 | 22% do prazo | 77% | nenhum |
| pesado, 16 partes, conjunto 0 | 127 | 78% | 1,29 | 78% | 140% | 0,9% |
| pesado, conjunto 1 | 128 | 71% | 1,41 | 72% | 141% | 0,3% |
| pesado, conjunto 2 | 127 | 73% | 1,37 | 73% | 126% | 0,3% |
| pesado, conjunto 3 | 127 | 74% | 1,36 | 75% | 125% | 0,3% |

Pelo `scemu-cli`, 60 s de um patch só: 15 s de CPU no leve e 42 s no pesado, com uns 3 s de boot dentro.

Por número de vozes:

| vozes | 0–15 | 16 | 32 | 48 | 64 | 80 | 96 | 112 | 128 |
|---|---|---|---|---|---|---|---|---|---|
| núcleo | 31% | 37% | 47% | 53% | 59% | 66% | 71% | 75% | 75% |

Com `--no-jit` (só o SH-2 muda): 40% no leve e 265% no pesado.  Não serve como alternativa.

### Onde vai o tempo (pesado, conjunto 0)

| parte | do total | pontos de um núcleo |
|---|---|---|
| geração das vozes, os dois chips XP, em C | 41% | 32 |
| SH-2: código do JIT e periféricos | 34% | 27 |
| DSP de efeitos, código do JIT | 19% | 14,5 |
| resampler 32 → 48 kHz | 3% | 2,5 |

O código do SH-2 é o do JIT que não está no DSP no fim do teste; pode levar junto um pouco de DSP já trocado.

### O que foi tentado

| medida | resultado |
|---|---|
| LTO | nada |
| PGO (compilar com o perfil de uso) | uns 5% menos CPU, áudio idêntico bit a bit; o `ld` do aparelho quebra na coleta, o `ld.gold` não |
| buffer de 256 | mesma CPU; blocos atrasados caem para 0,1% a 0,4% |
| ida e volta entre dois núcleos | 0,19 µs (99,9%: 0,28 µs), contra 31 µs de uma amostra |

### Repetir

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS_RELEASE="-O3 -mcpu=native -DNDEBUG" -DSCEMU_BUILD_PLUGIN=OFF
cmake --build build --target scemu-cli scemu-names scemu-bench -j4
python3 tools/zynthian/make_bench_midi.py /root/bench
build/scemu-bench /zynthian/zynthian-my-data/files/roland-xv/xv3080 /root/bench/heavy0.mid --perform
```

Cuidados:

- **Economia de energia**: depois de 20 minutos sem toque nem MIDI (`ZYNTHIAN_UI_POWER_SAVE_MINUTES`), o Zynthian
  passa o governor para `powersave`, 1,5 GHz, e tudo fica 1,6 vez mais lento.  Medir com ele acordado.
- **`perf`**: não instalar o pacote `linux-perf` pelo apt, que traz um kernel novo junto.  Baixar com `apt-get
  download` e extrair com `dpkg -x` numa pasta.
