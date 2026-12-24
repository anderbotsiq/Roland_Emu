# Roland XV-3080 no Zynthian

O emulador do XV-3080 como plugin LV2 no Zynthian (Raspberry Pi, Linux arm64): medições e detalhes técnicos.  **Para usar,
leia o [guia de uso](zynthian-guia.md).**  O código é
escrito no Windows, vai pelo GitHub e é compilado no próprio Zynthian.

**Escopo**: no Zynthian, só o XV-3080, num único bundle, `roland-xv3080.lv2`.  Nada dos outros modelos do projeto é
gerado, instalado ou medido lá; o código deles no núcleo fica como está.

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
  `pprop:trigger` é botão momentâneo (no Vangelis não funciona: Panic e Painel VNC usam dois scalePoints, veja "Zynthian
  Vangelis"); `pprop:notOnGUI` esconde a porta;
- os nomes dos scalePoints são ordenados pelo valor.

**Presets**: bancos `pset:Bank` com `rdfs:label` e presets ligados por `pset:bank`.  Bancos e presets aparecem em ordem
**alfabética** do nome, então os números precisam de zeros à esquerda.  O que o nome do preset tem no começo igual ao
do banco é cortado na tela.

**Snapshots**: guardam o preset escolhido e o valor de cada porta de controle.  **O State LV2 não é guardado.**  Por
isso a nvram (patches USER e ajustes do aparelho) tem que ser gravada pelo próprio plugin em arquivo.

**Atualização**: o script de atualização do Zynthian não apaga bundles de terceiros das pastas acima; só mexe em
alguns nomes conhecidos (Fase 6).

**VNC**: os dois servidores do aparelho estão ativos (Fase 5).

## ROMs

Pasta: `/zynthian/zynthian-my-data/files/roland-xv/xv3080/`.  Os arquivos são reconhecidos pelo conteúdo; a lista
está em [roms.md](roms.md).  Nenhuma ROM vai para este repositório.

## Fase 1: o XV-3080 cabe? (medido em 2026-12-12)

**Num núcleo só, não; com dois núcleos e PGO, sim** (os números estão mais abaixo).  O critério é 60% de um núcleo (fator
1,7 sobre o tempo real); num só, com as 128 vozes tocando, o XV-3080 toma de 71% a 81%.

### Num núcleo só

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

### O que foi tentado num núcleo só

| medida | resultado |
|---|---|
| LTO | nada |
| PGO (compilar com o perfil de uso) | uns 5% menos CPU, áudio idêntico bit a bit; o `ld` do aparelho quebra na coleta, o `ld.gold` não |
| buffer de 256 | mesma CPU; blocos atrasados caem para 0,1% a 0,4% |
| ida e volta entre dois núcleos | 0,19 µs (99,9%: 0,28 µs), contra 31 µs de uma amostra |

### Com dois núcleos e PGO (medido em 2026-12-12)

**Cabe.**  No pior caso o núcleo principal fica em 41% (o critério era 60%), e dez minutos seguidos com 127 vozes não
atrasam nenhum bloco, com o aparelho quieto ou com um FluidSynth tocando junto.

Os dois chips de som do XV-3080 correm ao mesmo tempo, cada um num núcleo (`scemu_set_parallel`, `src/core/relay.c`).
Em cada amostra o segundo núcleo faz as vozes de um chip enquanto o principal faz as do outro, e depois os efeitos dos
dois enquanto o principal segue com o SH-2.  O resultado é **idêntico bit a bit** ao de um núcleo só: treze casos
comparados (conjuntos pesados, um patch, trocas de patch, simulação analógica, blocos de 32 a 1024, 44,1 kHz), no áudio e no estado final
da máquina inteira.

A thread auxiliar:

- roda em `SCHED_FIFO` 64, um nível abaixo dos clientes do JACK (65); o `jackd` usa 70 e 80;
- não aloca, não espera trava e não toca em arquivo;
- **nunca roda no núcleo da thread do JACK, mas não é presa a um núcleo fixo**.  Presa, o sistema às vezes punha a thread
  do JACK justamente nele, e isso deu 4 blocos atrasados em 10 minutos com o FluidSynth.  Solta nos outros, nenhum;
- se atrasa, o principal faz o trabalho que ela ainda não pegou, e o atraso é contado.

Resultados, com buffer de 128 (2667 µs):

| teste | relógio | núcleo principal | auxiliar | 99,9% dos blocos até | pior bloco | atrasados |
|---|---|---|---|---|---|---|
| 10 min, 127 vozes, aparelho quieto | 2,4 GHz | 40,5% | 37,7% | 1672 µs | 2616 µs | **0** de 225 000 |
| 10 min, 127 vozes, FluidSynth tocando junto | 2,4 GHz | 42,6% | 39,1% | 1761 µs | 2623 µs | **0** de 225 000 |
| 10 min, 122 vozes, o código da Fase 2 | 2,4 GHz | 38,0% | 35,3% | 1563 µs | 2076 µs | **0** de 223 875 |
| 1 min, 128 vozes, os quatro conjuntos | 2,4 GHz | 40% a 41% | 37% a 38% | | 88% a 96% do prazo | 0 |
| o mesmo, buffer de 256 | 2,4 GHz | 39,5% | | | 85% do prazo | 0 |
| 1 min, 128 vozes | 1,5 GHz | 60% a 62% | 52% a 57% | | 130% do prazo | 37 a 48 de 21 375 |
| o mesmo, buffer de 256 | 1,5 GHz | 60,7% | | | 121% do prazo | 32 de 10 687 |

O núcleo principal por número de vozes:

| vozes | 0–15 | 16 | 32 | 48 | 64 | 80 | 96 | 112 | 128 |
|---|---|---|---|---|---|---|---|---|---|
| 2,4 GHz | 25% | 29% | 29% | 31% | 32% | 35% | 36% | 38% | 38% |
| 1,5 GHz | 35% | 39% | 43% | 46% | 49% | 53% | 55% | 58% | 59% |

Os 3 primeiros segundos ficam fora da conta (`--skip`).  Temperatura até 63 °C, sem throttling.  A folga do pior bloco
é pequena (98% do prazo com o FluidSynth): a média não diz tudo, e um
buffer de 256 no JACK é a saída se aparecer estalo num uso mais pesado do que estes.

### Limites conhecidos

**Voltar da economia de energia.**  Depois de 20 minutos sem toque nem MIDI o Zynthian baixa o relógio para 1,5 GHz.
A primeira nota o acorda, e o relógio volta de 18 a 83 ms depois dela (oito vezes medido).  Nesse intervalo:

| primeira coisa tocada | blocos atrasados |
|---|---|
| um patch, como num teclado | 0, nas cinco vezes |
| 16 partes de uma vez, 128 vozes em 0,1 s | de 0 a 16 |

Para nem isso acontecer, o próprio Zynthian tem o ajuste: no webconf, em *Interface → UI Options*, **Power-Save delay
(minutes) = 0** desliga a economia.  Nenhum arquivo dele é editado.  Neste aparelho já está em 0 (conferido em
2026-12-13), então este limite não se aplica a ele.

**Carregar outro instrumento enquanto toca.**  Medido com 127 vozes tocando, em 12 cargas de SoundFont e 3 partidas de
um plugin LV2 (`jalv`):

| o que foi carregado | blocos atrasados por carga | pior bloco | quando |
|---|---|---|---|
| SoundFont de 19 MB | 3 a 9 | 4,1 ms | nos primeiros 0,3 s |
| SoundFont de 148 MB, já na memória | 3 a 12 | 3,2 ms | nos primeiros 0,25 s |
| SoundFont de 148 MB, lido do cartão | 10 a 15 | 4,3 ms | por 0,1 s, 1,7 s depois |
| plugin LV2 abrindo | 3 a 7 | 3,1 ms | no começo e 5 s depois |

É disputa pela memória da placa, não falta de núcleo.  Na prática: **não carregar outros instrumentos enquanto toca ao
vivo**.

**Trocar de snapshot com o XV-3080 tocando** (medido em 2026-12-13, pela tela do aparelho, com acordes contínuos no
XV-3080 e no FluidSynth).  O zynthian-ui fecha o plugin e abre outro, mesmo que os dois snapshots o tenham:

| troca | XV-3080 | xruns por troca |
|---|---|---|
| XV-3080 nos dois snapshots | **mudo de 4,7 a 4,9 s** (5 vezes) | 0 a 2 |
| para um snapshot sem ele | cala em 0,1 s (3 vezes) | 0 |
| de um snapshot sem ele | soa 4,8 s depois do toque (3 vezes) | 1 a 2 |
| de **ZS3** (cena), no mesmo snapshot | **não para** (4 vezes) | 1 em 10 trocas, de 0,018 ms |

Os xruns, contados em trocas à parte com um tocador em C, vêm de 0,4 a 0,55 s depois do toque e duram de 8 a 65 ms: é o
Zynthian refazendo as chains.  O FluidSynth, nos dois snapshots, parou no máximo 0,3 s.  Só tocando, 60 s com os dois
instrumentos, nenhum xrun.

Ao vivo, portanto: **um snapshot só, e uma cena ZS3 para cada som**.  As cenas medidas mudavam o volume do XV-3080; com
troca de patch: de nada a 0,15 s de silêncio (Fase 4).

**Trocar o programa dos efeitos** (resolvido em quase tudo).  O firmware escreve o programa novo dos efeitos ao longo de
umas 60 amostras, e o JIT recompilava o programa inteiro em cada uma: de 4 a 9 blocos atrasados por troca.  Com os dois
núcleos ligados ele agora é compilado em partes de 32 passos, só as que mudaram (`xp_set_parts`).  O som continua
idêntico bit a bit, em 13 casos comparados.

| trocas de patch | antes | agora |
|---|---|---|
| no plugin, 32 trocas | 132 xruns | 1 |
| no plugin, 32 trocas com uma nota presa | 153 xruns | 0 |
| no `scemu-bench`, 60 trocas com notas (`changes.mid`) | | 6 blocos atrasados de 11 250, o pior de 5,2 ms |

**Um atraso alguns minutos depois de carregar** (achado no teste de 30 minutos, resolvido).  O tradutor do SH-2 guarda os
blocos traduzidos numa tabela que dobra quando enche.  A última vez, aos 32 768 blocos, levava de 2,7 a 3 ms dentro de um
bloco de áudio de 2,67 ms: um xrun por carga, depois de 1 a 4 minutos de música.  Agora a máquina em dois núcleos
(`xv3080_set_parallel`, que só o plugin do Zynthian usa) reserva 65 536 lugares ao carregar, ainda muda
(`sh2_jit_reserve`).  As músicas de teste usam uns 35 000.  O som é idêntico bit a bit.

**A primeira nota depois de carregar.**  O código do SH-2 é traduzido na primeira vez em que roda, e o primeiro acorde
pesado atrasava uns 11 blocos.  `src/host/warm.c` toca a máquina em silêncio logo depois da carga (2,5 s a mais em
cada modo); com isso sobram de 1 a 3, e só com 16 partes de uma vez.

## Fase 2: o plugin LV2 (testado em 2026-12-12)

`src/plugin/lv2`, opção `SCEMU_BUILD_LV2` do CMake, desligada fora do Zynthian.  Sai em
`build-pgo/lv2/roland-xv3080.lv2`; quem o instala é a Fase 3.

| porta | o que é |
|---|---|
| MIDI, saída L, saída R | em Patch, qualquer canal MIDI toca; em Performance, ver a Fase 4 |
| Modo | Patch ou Performance |
| Analog simulation | liga e desliga, ligada de fábrica; fora da tela desde a Fase 4 |
| Volume master | 0 a 127, de fábrica 64 |

Os outros controles são da Fase 4.

- **ROMs**: em `/zynthian/zynthian-my-data/files/roland-xv/xv3080/`.  A pasta `roland-xv` pode ser outra, pela variável
  `ROLAND_XV_DIR`.  Sem as ROMs o plugin abre, fica mudo e diz no log quais faltam.
- **`config.ini`**, opcional, na pasta `roland-xv`: as chaves de um perfil do emulador, e `cores = 1` para um núcleo só.
- **Carga**: numa thread à parte, muda enquanto isso; uns 4 s, com o aquecimento nos dois modos dentro.  Aquecido só em
  Patch, o primeiro acorde de uma Performance dava de 10 a 12 xruns.
- **Memória do aparelho** (patches USER, ajustes): em `xv3080/nvram.bin`, gravada fora da thread de áudio, num arquivo
  temporário que só então toma o nome.  O XV-3080 anota ali cada patch escolhido; para poupar o cartão, grava no máximo
  uma vez por minuto, e sempre ao fechar.  Se a energia cair, perde-se no máximo o último minuto, mais ou menos.
- **State LV2**: a máquina inteira, para os hospedeiros que o guardam.  Os snapshots do Zynthian não guardam.

Testes no `jalv`, no JACK do próprio aparelho, sem ligar nada às saídas de som:

| teste | resultado |
|---|---|
| 10 min de 16 partes, umas 120 vozes, gravados do começo ao fim | 2 xruns no primeiro acorde, **nenhum depois**; 40,9% de um núcleo e 37,9% de outro; 62 °C, sem throttling |
| o primeiro minuto disso, três vezes | 1, 3 e 3 xruns: no primeiro acorde, 1 s antes dele (na troca dos patches) e, numa vez só, aos 57 s |
| 26 trocas de patch em 140 s | `nvram.bin` gravado 3 vezes |
| patch USER renomeado por SysEx, plugin fechado e reaberto | o nome continua lá |
| State salvo e posto numa instância nova | volta o patch certo, em 0,1 s |
| duas instâncias ao mesmo tempo, uma nota em cada | as duas tocam; carga pesada nas duas não foi medida |
| sem as ROMs; fechado no meio da carga | mudo, sem erro; sai limpo |

Ao repetir no `jalv`: o `jack-smf-player` vai com `-t`.  Com `-n` ele não começa a tocar, e sem nenhum dos dois liga o
transporte do JACK, que é de todo o Zynthian, e o deixa ligado.  Gravar e olhar o pico: um teste mudo também dá 0 xruns.

O `lv2_validate` reclama de uma coisa só, `lv2:displayPriority`: o LV2 não define essa propriedade, mas é ela que o
zynthian-ui lê para ordenar os controles (os plugins Calf fazem o mesmo).

## Fase 3: a instalação (feita em 2026-12-13)

No Zynthian, com o projeto em `/root/roland-xv` e as ROMs no lugar:

```
/root/roland-xv/zynthian/install.sh
```

Atualiza o código, compila com o PGO (uns 5 minutos, só se o código mudou), põe o bundle em
`/zynthian/zynthian-plugins/lv2`, registra e habilita o XV-3080 no catálogo, e reinicia a interface só quando precisa.
Rodar de novo sem novidade não muda nada.  Opções: `--no-update`, `--rebuild`, `--no-restart` e `--remove`, que desfaz a
instalação e deixa as ROMs e a `nvram.bin`.

- Antes de trocar qualquer coisa, guarda em `/root/backup-roland-xv/DATA/HORA` o catálogo, o último estado aberto, a
  `nvram.bin` e o bundle anterior.
- **Catálogo** (`zynthian/catalogue.py`): escrito pelas funções do próprio zynthian-ui, as mesmas do webconf.  A busca
  padrão dele registra também todo plugin ainda fora da lista, e aqui trocava o "MIDI Channel Filter" pelo do Carla, de
  mesmo nome; por isso só a linha do XV-3080 é aproveitada.  Se ele for desligado no webconf, continua desligado.
- **webconf**: tem o catálogo na memória e escreveria o antigo por cima; é reiniciado quando o catálogo muda.
- **Interface**: lê as portas dos plugins uma vez, ao iniciar.  Reinicia pelo comando dela mesma (`RESTART_UI`), que antes
  guarda o que está aberto.  Só biblioteca nova não pede reinício: vale na próxima chain.

Conferido no aparelho, pela tela:

| teste | resultado |
|---|---|
| lista de instrumentos | "Roland XV-3080" em *Add Instrument Chain*, categoria Synth |
| chain no canal 2, ao lado do FluidSynth | ligada ao roteador MIDI e ao mixer; toca no canal 2 e não no 1 |
| página *Sistema* | Modo, Analog simulation e Volume master; o volume muda arrastando na tela |
| estado salvo e aparelho reiniciado | o XV-3080 volta sozinho, com o volume salvo |
| plugin fechado pelo Zynthian logo depois de mudar um patch USER | fecha em 0,06 s, com a `nvram.bin` gravada; o Zynthian espera até 5 s |

O Anderson tocou depois com o teclado dele, sem problema.

## Fase 4: a lista de timbres e as páginas de controle (feita em 2026-12-13)

### Os timbres

`tools/zynthian/xv_names.c` (`xv-names`) liga a máquina com as ROMs e as placas do `config.ini`, seleciona cada programa
por MIDI e lê o nome no visor dela.  As letras do banco e os algarismos são desenhos do próprio firmware: a ferramenta os
aprende em programas conhecidos, e só aceita o que o visor confirma.  `zynthian/gen_presets.py` faz disso presets LV2, e o
`install.sh` roda os dois quando as ROMs, as placas ou o `config.ini` mudam (1 min 34 s, sem placas; as placas SRX, uma a
uma, em [Expansões SRX](#expansões-srx-feita-em-2026-12-15)).  `--presets` refaz a
lista à força, para quando os patches USER mudarem de nome.

| banco na tela | o que tem | Bank MSB / LSB |
|---|---|---|
| Patch USER | 128 | 87 / 0 |
| Patch PR-A a PR-F | 128 em cada | 87 / 64 a 69 |
| Patch GM | 256, do General MIDI 2 | 121 / a variação |
| Ritmo | 4 USER, 12 PR, 9 GM2 | 86 / 0, 86 / 64 a 69, 120 / 0 |
| Performance | 64 USER, 64 PR | 85 / 0, 64, 65, no canal 16 |
| SRX-02 Concert Piano ... | os patches e os ritmos de cada placa da pasta `srx` | 93 / o LSB da placa; ritmos em 92 |

- São 1305 sem placas.  Os 912 nomes USER e PR foram conferidos por um segundo caminho, o SysEx: todos iguais.
- Os nomes são das ROMs: a lista é feita no aparelho, em `/zynthian/zynthian-plugins/lv2/roland-xv3080-presets.lv2`, e
  nunca entra no repositório.
- As Performances não estavam no pedido.  Entraram porque, sem elas, o controle Modo levaria sempre à mesma.
- Cada preset ajusta Modo, Bank MSB, Bank LSB e Program.  O plugin espera os quatro assentarem 10 ms, manda uma seleção só
  e devolve os controles que estavam fora do neutro, porque em Patch a máquina os zera a cada troca.
- O Zynthian traz um instrumento de volta pelo preset e, logo depois, pelo valor de cada controle.  Quando o patch tinha
  sido escolhido no painel ou no Program, os dois discordam, e vale o segundo.  O `jalv` aplicava os dois fora de ordem e
  voltava o patch do preset, com o Program mostrando o outro.  Por isso o plugin não se declara `state:threadSafeRestore`,
  e o `jalv` aplica o preset na hora.  Em 400 trocas de preset sem notas soando, nenhum bloco a mais foi pulado (5 xruns,
  contra 4 com a declaração).
- O nome do timbre aparece no mixer e no título da chain.  Numa troca por ZS3 com a tela de controle aberta, os valores
  mudam na hora, mas o título só se atualiza ao sair e voltar: é da interface do Zynthian.

### As páginas

| página | controles |
|---|---|
| Principal | Volume, Pan, Reverb, Chorus |
| Timbre | Cutoff, Resonance, Attack, Release: de −64 a +63, 0 é o valor do patch |
| Expressão | Modulation, Portamento, Portamento Time, Bend Range (semitons) |
| Sistema | Modo, Volume master, Panic, Painel VNC (Fase 5) |
| Banco e programa | Program, Bank LSB, Bank MSB |

A quinta página existe porque o `jalv` não enxerga portas escondidas, e um preset não conseguiria ajustá-las.  Antes de
todas fica *MIDI Controllers*, que o Zynthian põe em qualquer instrumento.

Meios conferidos no firmware: CC 7, 10, 91, 93, 74, 71, 73, 72, 1, 65 e 5, e RPN 0 para o bend; Panic manda CC 64, 123 e
120.  Só o 123 não basta: com o pedal apertado as notas continuam.

- **Neutros**: Volume 100, Pan 0, Reverb e Chorus 127, Cutoff a Release 0, Bend Range 2.  No neutro o plugin não manda nada
  e o patch soa como foi feito.  Reverb e Chorus só diminuem: 127 é a quantidade do próprio patch.
- **O efeito depende do timbre**: um patch sem chorus não muda com o Chorus, nem um sem modulação com Modulation.  Nos kits
  de ritmo, Cutoff, Resonance e Release não agem.
- **Analog simulation** saiu da tela: muda de 0 a 0,25 dB, e só nos extremos agudos.  Pela regra de só mostrar o que se
  ouve, fica ligada e escondida (`pprop:notOnGUI` no `.ttl`).
- **Performance e canal MIDI**: 89 das 128 Performances de fábrica não têm parte nenhuma no canal 2.  Uma chain que toca
  num canal só é levada ao canal 1 da máquina; se chegam canais diferentes com menos de 10 s entre eles, como numa música,
  cada um toca a sua parte.  Escolher outro timbre recomeça a contagem.

`tools/zynthian/test_controls.py` prova cada controle pelo som, nos dois modos: nível, equilíbrio, brilho, ataque, cauda e
altura das notas, antes e depois.  Todos agem.  Alguns números, em Patch:

| controle | efeito medido |
|---|---|
| Volume 40 | −15 dB |
| Pan −64 e +63 | 22 dB para a esquerda, 19 dB para a direita |
| Cutoff −45 e +45 | brilho de uns 510 Hz para 310 e 1640 Hz |
| Attack +45 | −41 dB no primeiro décimo de segundo |
| Release +50 | +34 dB depois de soltar as teclas |
| Reverb 0 | −23 dB na cauda |
| Bend Range 12 | 12,0 semitons (2,1 com 2) |
| Panic, pedal apertado | de −35 dB para −88 dB, na primeira e na segunda vez |

### No aparelho

| teste | resultado |
|---|---|
| escolher banco e timbre pela tela | toca na hora; o `jalv` aplica o preset em 2 a 17 ms |
| 60 presets seguidos em 6 s | 3 xruns, e continua tocando |
| MIDI Learn nos 18 controles, com um teclado simulado | todos aprendem e obedecem; Modo só vai a Performance com o valor 127 |
| troca de ZS3 com troca de timbre, tocando | de nada a 0,15 s de silêncio; 3 xruns em 10 trocas |
| 60 s tocando pela interface | nenhum xrun |
| interface reiniciada | volta o timbre, com o Cutoff salvo |
| 58 s de 16 partes, duas vezes | 2 e 1 xruns; 37% de um núcleo e 35% de outro |

O Anderson fez depois o MIDI Learn do Cutoff com um knob do teclado dele, e o valor acompanhou.  Pela tela: segurar o dedo
no quadro do controle por 1 segundo, tocar em *Chain learn ...* e girar o knob.  Para guardar a ligação, salvar um snapshot.

### Repetir

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS_RELEASE="-O3 -mcpu=native -DNDEBUG" -DSCEMU_BUILD_PLUGIN=OFF
cmake --build build --target scemu-cli scemu-names scemu-bench scemu_lv2 -j4
python3 tools/zynthian/make_bench_midi.py /root/bench
build/scemu-bench /zynthian/zynthian-my-data/files/roland-xv/xv3080 /root/bench/heavy0.mid --perform
```

Com o PGO (uns 10 minutos, em `build-pgo`) e os dois núcleos, na prioridade de um cliente do JACK:

```
tools/zynthian/build_pgo.sh /zynthian/zynthian-my-data/files/roland-xv/xv3080 build-pgo scemu-bench scemu_lv2
chrt -f 65 build-pgo/scemu-bench /zynthian/zynthian-my-data/files/roland-xv/xv3080 /root/bench/heavy0.mid --perform --parallel --realtime --lates
```

Os controles, um a um, pelo som, numa cópia dos dados (o teste escreve na `nvram.bin`; uns 60 s):

```
cp -r /zynthian/zynthian-my-data/files/roland-xv /root/bench/data
/zynthian/venv/bin/python3 tools/zynthian/test_controls.py build-pgo/lv2/roland-xv3080.lv2 /root/bench/data
```

Cuidados:

- **Economia de energia**: depois de 20 minutos sem toque nem MIDI (`ZYNTHIAN_UI_POWER_SAVE_MINUTES`), o Zynthian
  passa o governor para `powersave`, 1,5 GHz, e tudo fica 1,6 vez mais lento.  Medir com ele acordado.
- **`perf`**: não instalar o pacote `linux-perf` pelo apt, que traz um kernel novo junto.  Baixar com `apt-get
  download` e extrair com `dpkg -x` numa pasta.

## Fase 5: o painel completo pelo navegador (feita em 2026-12-13)

O painel do XV-3080, o mesmo do plugin do Mac (visor, LEDs, botões, VALUE, editor), numa janela vista do PC ou do celular
pelo VNC que o Zynthian já tem.

**Abra o painel para editar, feche para tocar.**  Abrir a janela ou trocar de página no editor pode dar um estalo se muita
coisa estiver tocando.  Aberta e parada, ela não atrasa o áudio.

### Como abrir

1. No webconf, *Interface > UI Options*, a opção **Enable VNC** ligada.  Já está ligada neste aparelho.
2. Na tela do Zynthian, a chain do XV-3080, página **Sistema**, botão **Painel VNC**.
3. No navegador do PC ou do celular: `http://zynthian.local:6081/vnc.html`, *Connect*, com a senha do webconf.

**O nome da página tem de estar em vermelho.**  Em cinza, o Zynthian está só escolhendo a página e ignora todo toque nos
controles, sem avisar.  O botão **SEL/YES** alterna entre os dois estados.  Vale para qualquer instrumento e qualquer
controle, inclusive o Panic.

Um toque curto basta (segurar mais de 0,3 s abre as opções do controle, do próprio Zynthian), e a janela leva uns 2 s para
aparecer.  O mesmo botão fecha, mas não nos primeiros 4 s, para um segundo toque apressado não a fechar; o X da janela
também fecha.  Fechar não para nem muda o som; abrir de novo mostra o estado do momento.
O plugin sempre começa com a janela fechada.  Com o VNC desligado o botão não faz nada.

- **Mouse**: clicar nos botões; no VALUE, a rodinha ou arrastar.  **Teclado**: os atalhos de
  [keybindings.md](keybindings.md), depois de clicar na janela.
- **O que se escolhe no painel chega ao Zynthian**: Modo, Program, Bank MSB e LSB e Volume master acompanham
  e voltam com o snapshot e depois de reiniciar (Fase 4).  O contrário também: um timbre escolhido na tela aparece no
  painel.
- **Uma edição de parâmetro** (o Level do patch, por exemplo) muda a máquina na hora, mas fica nela, como numa XV de
  verdade: para não perder, WRITE grava num patch USER.  O snapshot não guarda edições.

### Como é feito

- O bundle tem uma segunda biblioteca, `roland-xv3080-ui.so` (28 MB, com as fontes e o editor), que só o hospedeiro que
  mostra janelas carrega.  A janela (`src/plugin/lv2/ui.c`) conversa com o plugin por mensagens atom nas portas `events` e
  `notify`, definidas em `panel.h`, e nunca toca na máquina.
- **`ui:showInterface`, e não `ui:X11UI`**: com uma janela X11 o Zynthian abre o plugin no `jalv.gtk3`, que termina quando
  a janela fecha, e o som vai junto.  Com uma janela própria ele usa o `jalv -s`, que continua.  O `zynthian_lv2.py`
  decide isso procurando palavras nos `.ttl`: o endereço inteiro de `showInterface` tem de estar lá, e nenhum dos nomes
  dos outros tipos, nem em comentário.
- O `engine_config.json` guarda o tipo da janela (`"UI": "UI"`); numa instalação de antes do painel, o `install.sh` o
  corrige (`zynthian/catalogue.py`).
- A XV-3080 não manda MIDI quando o VALUE troca o patch, e perguntar por SysEx escreve "Now Transmitting" no visor.  O
  plugin lê a escolha na SRAM da máquina, onde o firmware 1.11 a guarda compactada.

### O custo

O Pi não tem GPU para essa tela: tudo é desenhado pelo processador, na mesma memória de onde sai o som.  Medido com cargas
artificiais ao lado de 16 partes: conta pura não atrasa o áudio; copiar memória atrasa, muito.  Por isso:

- só os retângulos que mudaram são desenhados e vão para a janela (`damage.cpp`, posto entre a biblioteca da janela e o
  seu desenho pelo linker, só nesta biblioteca: o CLAP e o Mac não mudam).  Comparado com o desenho inteiro, pixel a
  pixel, em 69 quadros: no máximo 1 nível em 255 de diferença;
- o desenho é feito numa thread só, com `nice` 10, fora dos núcleos onde estão a thread do JACK e a auxiliar;
- cada quadro é seguido de um descanso proporcional.  Com a máquina carregada (acima de 36% do tempo de um bloco), no
  máximo dois quadros por segundo, salvo se o mouse ou uma tecla pedir, e as notas tocadas deixam de acender no teclado e
  nos medidores da janela.

| janela aberta | antes | agora |
|---|---|---|
| um quadro com música tocando | uns 500 ms de CPU | uns 8 ms |
| CPU da janela com 16 partes tocando, sem mexer nela | 28% a 46% de um núcleo, já com descanso entre os quadros | menos de 1% |
| parada, em silêncio | 0,4% | 0,4% |
| girando o VALUE, dois patches por segundo | | 7% a 9% |

Servidor VNC, com um cliente pedindo a tela como o navegador: de 0 a 2%.

**O áudio** (16 partes, `heavy0.mid`, em Performance; xruns depois do primeiro acorde):

| situação | xruns |
|---|---|
| janela fechada, 140 s | 0 |
| janela abrindo | 4, nos primeiros 2 s |
| **janela aberta e parada, os 7 minutos seguintes** | **0** |
| abrir e fechar a janela a cada 3 s, por 60 s | 22 |
| trocar de página do editor a cada 0,6 s, por 50 s | uns 10 |
| girar o VALUE em Performance, 2 por segundo, 60 s | 44 |
| as mesmas trocas de Performance pelo Zynthian, sem janela | 49 |

As três primeiras linhas são da versão instalada, numa instância à parte, com a do Zynthian aberta ao lado.  As quatro de
baixo são de antes do último ajuste, o limite de dois quadros por segundo.  As trocas de Performance custam quase o mesmo
com ou sem janela: é a máquina carregando 16 patches.

**Olhar a tela principal do Zynthian pelo VNC** (porta 6080) é outra coisa, do próprio Zynthian: o `x11vnc`.
Numa das medições, com um cliente ligado a ele, houve uma rajada de uns 100 xruns em uns 3 minutos com a janela do
XV-3080 fechada.  A causa não foi isolada, mas para tocar ao vivo convém fechar as duas páginas.

### Fechar e reiniciar

Testado no aparelho com a versão instalada, pela tela e pelo comando de reinício do próprio Zynthian:

| teste | resultado |
|---|---|
| reiniciar a interface, painel fechado, 3 vezes | o `jalv` sai em 0,8 s; a tela volta em 13 s |
| reiniciar a interface, painel aberto, 3 vezes | o `jalv` sai em 0,5 a 1,2 s; a tela volta em 13 s |
| remover a chain com o painel aberto | o `jalv` e a janela saem em 0,9 s |
| trocar para um snapshot sem o XV-3080, painel aberto, 3 vezes | saem em menos de 1 s |
| carregar de novo o mesmo snapshot com o painel aberto | o antigo sai, o novo entra com a janela fechada |

Em nenhum caso sobrou processo, thread, janela ou porta do JACK.

**Tela preta ao reiniciar a interface**: aconteceu uma vez, em 2026-12-13, com a versão anterior do plugin aberta, e não
foi ele.  O retrato das threads mostrou o reinício parado em `rebuild_midi_graph`, à espera da trava do `zynautoconnect`,
antes de o Zynthian pedir ao plugin que fechasse.  Uma hora e meia antes, um teclado MIDI Bluetooth caiu e voltou, e o
registro dele falhou (`ZynAutoConnect ERROR: list index out of range`).  `midi_autoconnect` e `audio_autoconnect` pegam a
trava e não a soltam quando há um erro no meio.  Dali em diante o Zynthian não liga mais nada novo e o *Restart UI* não
termina.  Para ver se é o caso: `journalctl -u zynthian | grep "ZynAutoConnect ERROR"`.  Para sair dele: `systemctl restart
zynthian`, ou desligar e ligar o aparelho.

### Limites

- O nome do timbre no título da tela do Zynthian é o do último preset escolhido nela: não muda quando a escolha é feita
  no painel.  Os controles da página *Banco e programa* mudam.
- Em GM e GS a escolha não é informada ao Zynthian.
- Clicar no VALUE, em vez de girar, abre a lista de favoritos da máquina (*FAVORITE Select*), como no aparelho de verdade.
  EXIT volta.  Numa posição vazia da lista nada é escolhido, e o Zynthian fica com o último patch.
- Depois de desligar e religar a XV pelo botão POWER, o editor mostra os valores de antes até o READ, como no Mac.
- As janelas de abrir e salvar arquivos do editor não foram testadas no VNC.
- Um firmware que não seja o 1.11 toca, mas não informa a escolha do painel.

## Fase 6: os testes finais (feitos em 2026-12-14)

### Estresse

O XV-3080 aberto pelo próprio Zynthian, em Performance, com 16 partes e umas 127 vozes o tempo todo (`heavy0.mid`, de 10
minutos, repetida).  O som do plugin foi gravado e conferido do começo ao fim.

| teste | xruns durante a música | processador (dois núcleos) | temperatura máxima |
|---|---|---|---|
| 30 min, janela fechada, commit `56cd775` | 1, de 0,15 ms, aos 3min42s | 39% e 37% | 63 °C |
| 10 min, janela aberta e parada, vista no navegador, `56cd775` | 0 | 40% e 37%; a janela, 0,2% | 63 °C |
| 10 min, janela fechada, recém-ligado, com a correção (`87b2927`) | 0 | 40% e 37% | 66 °C |

- O relógio ficou em 2,4 GHz, sem throttling em nenhum dos três.
- Nos de janela fechada houve também 1 xrun nos primeiros 3 s de cada começo de música: é o das 16 partes de uma vez (Fase
  1) ou o do tocador de teste entrando e saindo do JACK.
- O xrun dos 3min42s era do plugin e foi corrigido: "Um atraso alguns minutos depois de carregar", na Fase 1.  Os 30 minutos
  inteiros não foram repetidos com a correção.
- **Memória**: de 209 a 221 MB em 30 minutos, com só 0,5 MB nos últimos 15.  Com a janela aberta, uns 425 MB.
- Não medido: duas instâncias com carga pesada, e a janela sendo usada durante uma música inteira.

### Ligar

Reiniciado pelo comando do próprio Zynthian, três vezes com o XV-3080 aberto; tempos desde o início do kernel:

| momento | segundos |
|---|---|
| a interface começa | 6,2 a 6,4 |
| o Zynthian abre o instrumento | 17,0 a 17,4 |
| o XV-3080 está carregado | 18,6 a 19,2 |
| pronto para tocar, depois do aquecimento de 3,2 s | uns 22 |

Com um FluidSynth no lugar dele, o Zynthian abre o instrumento aos 17,3 s: o plugin não atrasa a partida.  O aquecimento foi
medido numa instância à parte.  Do comando de reiniciar até tocar são uns 35 s.  O tempo entre ligar na tomada e o início do
kernel não foi medido.  O instrumento volta sozinho, sem xrun na partida.

### A atualização do Zynthian

**Executada em 2026-12-15**, depois de lida e simulada, com o mesmo script do menu *Admin > Update Software*.  Este aparelho já
estava na última versão estável, `oram-2601.1`, com as receitas em dia (`20260127.1`).  Tudo foi comparado com um backup
feito antes (`/root/backup-roland-xv/2026-12-14/antes-da-atualizacao`), e o resultado foi o previsto:

| parte | efeito |
|---|---|
| código do Zynthian (ui, sys, webconf, data, zyncoder) | nenhum: congelado na versão; desfaz edições locais, e não há nenhuma |
| pacotes Debian | nenhum a instalar ou remover |
| `zyncoder` e `zynlibs` | compilados de novo, iguais |
| arquivos de sistema e de boot | reescritos com o mesmo conteúdo |
| área de trabalho do VNC (xfce) | volta ao padrão do Zynthian em dois arquivos |
| catálogo de plugins | entram 19 do Carla, desligados, e o "MIDI Channel Filter" passa a ser o do Carla, de mesmo nome |
| interface e webconf | reiniciados |
| **XV-3080** | bundle, presets, ROMs e `nvram.bin` ficam; no catálogo continua registrado e ligado |

Levou 2 minutos, sem erro.  Depois dela:

| conferido | resultado |
|---|---|
| `/etc`, boot, pacotes, código do Zynthian | iguais ao backup |
| catálogo | 1110 → 1129 entradas, as mesmas 266 ligadas; a do XV-3080 igual |
| bundle, presets, ROMs, `nvram.bin`, snapshots | iguais ao backup |
| `install.sh` | "Já instalado e em dia: nada a fazer" |
| XV-3080 aberto pelo Zynthian, 60 s de 16 partes | toca, com o mesmo uso de processador; 2 xruns só no primeiro acorde |
| o estado do usuário (FluidSynth) | volta como estava |

Uma versão nova do Zynthian pode mudar mais: depois dela, conferir se o XV-3080 abre e, se preciso, rodar o `install.sh`.

### O macOS

O workflow do GitHub Actions passou inteiro no branch `zynthian`, em `56cd775`, `87b2927`, `9dfb83a` e `2b23155` (com as placas SRX): compilação Universal,
`clap-validator`, `auval` dos três plugins, `pluginval` e a janela no programa de teste.  Ele não tem ROMs, então não confere
o som.

## Expansões SRX (feita em 2026-12-15)

O XV-3080 de verdade tem dois slots de placa SRX, E e F.  O plugin faz o mesmo: quantas placas houver na pasta, duas em uso
de cada vez.  O firmware não foi mexido para passar disso.

### As placas

Ficam em `/zynthian/zynthian-my-data/files/roland-xv/xv3080/srx/`, uma por arquivo, com qualquer nome, e nunca vão para o
GitHub.  O plugin as lê ao abrir (as dez em 0,04 s) e reconhece cada uma pelo número gravado nela.  Um arquivo que não é
placa, que está incompleto ou que repete o número de outra fica de fora, e o `install.sh` avisa.

As dez do Anderson foram conferidas uma a uma (tamanho, CRC e o conteúdo, pelo `--board-contents`) e copiadas com o CRC igual.
Todas têm 32 MB e estão completas:

| arquivo | placa | patches | ritmos |
|---|---|---|---|
| EXP01.bin | SRX-08 Platinum Trax (JUNO-DS EXP-01) | 448 | 21 |
| EXP02.bin | SRX-07 Ultimate Keys (JUNO-DS EXP-02) | 475 | 11 |
| EXP03.bin | SRX-09 World Collection (JUNO-DS EXP-03) | 414 | 12 |
| EXP04.bin | SRX-02 Concert Piano | 50 | 0 |
| EXP05.bin | SRX-12 Classic EPs | 50 | 0 |
| EXP06.bin | SRX-03 Studio SRX | 128 | 12 |
| EXP07.bin | SRX-10 Big Brass Ensemble | 100 | 0 |
| EXP08.bin | SRX-04 Symphonique Strings | 128 | 0 |
| EXP09.bin | SRX-11 Complete Piano | 42 | 0 |
| EXP10.bin | SRX-06 Complete Orchestra | 449 | 5 |

Os três primeiros são imagens do JUNO-DS com outro número de placa.  O plugin os renumera na memória (é a correção da v0.3.0,
`80f6368`).

### Como funciona

- **Página Expansões**: Slot E e Slot F, cada um com *Vazio* e as placas pelo nome.  A mesma placa não fica nos dois:
  escolhida num slot, ela sai do outro.
- **Lista de timbres**: cada placa é um banco (*SRX-08 Platinum Trax*), com os patches (*SRX-08 001 ...*) e depois os ritmos
  (*SRX-08 Ritmo 001 ...*).  São 3650 timbres em 20 bancos: 1305 do XV-3080 e 2345 das placas (2284 patches e 61
  conjuntos de ritmo).  O `install.sh` lê os nomes no visor da máquina, uma placa de cada vez no slot E.
- **Troca sozinha**: o Zynthian lê a lista de presets uma vez só, ao abrir o instrumento, e não a muda com ele aberto.  Por
  isso as dez placas aparecem sempre.  Escolher um timbre de uma placa que não está nos slots põe a placa num slot sozinha:
  no vazio ou, se os dois estão ocupados, no lugar da que foi trocada há mais tempo.  Só uma escolha nova faz isso.  Se um
  slot muda e a placa do timbre escolhido sai, ela fica fora, e o timbre fica mudo, como na máquina.  O timbre que volta com
  um snapshot também não é escolha nova: valem os slots do snapshot.
- **A troca**: o plugin abaixa o som em até 0,2 s e reinicia a máquina emulada com as placas novas, na thread auxiliar.
  Fica mudo durante a troca e volta no mesmo patch ou Performance.  Os outros instrumentos continuam tocando.
- **O que fica guardado**: o snapshot e cada ZS3 guardam os slots (são os valores dos controles Slot E e Slot F).  O
  `roland-xv/placas.conf` guarda a última escolha, e vale quando nada diz outra coisa: ao abrir o instrumento sem snapshot,
  ou com um snapshot de antes das placas.

### Medido

| teste | resultado |
|---|---|
| troca pela tela do Zynthian, do toque no timbre até ele soar | 3,1 a 3,6 s, contando os 0,9 s do próprio toque |
| troca no ambiente de teste (o plugin mede fechar e abrir a máquina) | 4,0 a 5,2 s |
| memória | uns 195 MB sem placas, mais uns 30 MB por placa; 280 MB com duas, depois de 10 min de música |
| as 10 placas: o primeiro, o do meio e o último patch, e o primeiro ritmo | 35 de 36 soam; o mudo é o SRX-07 475 |
| SRX-07, mais 7 patches | 001, 100, 250 e 400 soam; 470, 474 e 475 ficam mudos |
| 16 partes com patches das duas placas (SRX-08 e SRX-06), 10 min, duas vezes | 1 e 0 xruns depois do primeiro acorde (2 no primeiro acorde, como sempre); 41% e 38% de dois núcleos; 60 °C, sem throttling |
| 6 trocas de placa com um FluidSynth tocando acordes, gravado | nenhum xrun; no FluidSynth, nenhum estalo e nenhum buraco |
| interface do Zynthian reiniciada | voltam as placas, o timbre e o som |
| snapshot com outras placas nos slots | carregado, os slots passam a ser os dele |
| Slot E girado para fora da placa do timbre escolhido | a placa fica fora; nenhum xrun na troca |

- **Os mudos do SRX-07**: alguns patches do arquivo EXP-02 pedem ondas que não estão nele (uns 20; já visto na v0.3.0, em
  [macos.md](macos.md)).  Não é efeito da troca.
- **Trocas de timbre seguidas**: com 60 trocas a cada 0,6 s, tocando, houve 3 e 1 xruns nos bancos PR e 14 nos das placas
  (SRX-11 e SRX-12), sempre uns 0,19 s depois da troca.  Sem o plugin, na `scemu-bench` com as duas placas (`--board`), 60
  trocas a cada 1,5 s deram 12 blocos atrasados nas placas e 9 nos PR.  O custo é do firmware trocando de patch, não do
  código das placas, e a tabela do tradutor do SH-2 não cresce nem descarta código durante a música.  Ao vivo: trocar de
  timbre entre as frases.

### Ao vivo

- **Um snapshot por par de placas.**  Dentro dele, ZS3 com timbres das duas placas dos slots trocam sem parar o som.
- Um ZS3 guarda também os slots.  Se dois ZS3 do mesmo snapshot têm placas diferentes, passar de um ao outro troca a placa,
  e o XV-3080 fica mudo de 3 a 5 s.
- O mesmo acontece ao escolher, no meio da música, um timbre de uma placa que não está nos slots.

### Repetir

```
build-pgo/xv-names /zynthian/zynthian-my-data/files/roland-xv --placa /zynthian/zynthian-my-data/files/roland-xv/xv3080/srx/EXP01.bin
chrt -f 65 build-pgo/scemu-bench /zynthian/zynthian-my-data/files/roland-xv/xv3080 /root/bench/heavy0.mid --perform --parallel --realtime --lates --board /zynthian/zynthian-my-data/files/roland-xv/xv3080/srx/EXP01.bin --board /zynthian/zynthian-my-data/files/roland-xv/xv3080/srx/EXP10.bin
```

O primeiro lista os timbres de uma placa (tipo, placa, nome da placa, número, MSB, LSB, programa, nome do timbre).  O segundo
toca a música pesada com as duas placas nos slots.

## Zynthian Vangelis (cartão novo, testado em 2026-12-18 e 19)

O mesmo Pi 5, com a imagem oficial do Vangelis num cartão novo.  O cartão do Oram ficou guardado, sem mudança.

### O aparelho

| item | valor |
|---|---|
| imagem | oficial estável de 2026-10-15, num SanDisk de 128 GB; mesmo nome (`zynthian`) e mesmo IP |
| Zynthian | `vangelis-2612.2` (ui e webconf `2612.1`); receitas até `20261111.1` |
| sistema | Debian 13, kernel 6.18, Python 3.13, gcc 14, **sem `ld.gold`** |
| áudio | JACK em `hw:DAC` (*Custom device* na página de áudio do webconf), 48000 Hz, 128 amostras |
| senha do root | a padrão, `opensynth` |

### A passagem do Oram

A regra da equipe do Zynthian foi seguida: **os dados copiados à mão, a configuração do Oram não restaurada** (ela quebra a
imagem nova), e a atualização rodada depois.

- **Copiados do backup** (`XV3080-2026-12-15`, sem mudar o original): as ROMs e as 10 placas SRX (13 arquivos, conferidos
  pelo SHA-256), `nvram.bin`, `placas.conf`, `painel.conf` e os 19 snapshots do Oram, num banco próprio, **`001-Oram`**.
- **A atualização** pelo terminal precisa do mesmo `PATH` do menu, com `/zynthian/zynthian-sys/sbin`.  Sem ele, a primeira
  receita para em `generate_lv2_presets_hydrogen2fabla.py: command not found`, antes de mudar qualquer coisa.  Com ele
  entraram as receitas `20261016.1`, `20261028.1` e `20261111.1`.
- **Os snapshots do Oram abrem**, com estas faltas, que não são do XV-3080:

| snapshot | falta |
|---|---|
| 008 (Drone) | o engine JV/ZynChorus, que não existe no Vangelis |
| 009 (Zynesthesia) | o sfz StereoRhodes |
| 014 (Useless) | o sfz Salamander Drumkit (há um pacote dele no webconf) |
| 016, 018, 019 | o piano `Salamander/Grand Piano V2.sfz`; no Vangelis é `Zynthian Salamander Grand/AccurateSalamanderGrand-Z.sfz` |
| 017 | `MS50-Ensemble.sf2`, que não estava nem no cartão do Oram; o FluidSynth toca no lugar a SoundFont padrão do Debian |
| 020 | nada: foi gravado com a SRX-06 e a SRX-03 nos slots e um timbre da SRX-10, e fica mudo pela regra dos slots |

  Faltavam também as SoundFonts do usuário e o Virtual JV; foram copiados (abaixo).

- **Duas oitavas acima**: o `last_state` do Oram tem *Global Transpose* +24 (`midi_transpose`), uma opção do Zynthian.  O
  plugin toca a nota 60 como C4 (teste l).

### SoundFonts e Virtual JV (2026-12-19)

Copiados do cartão do Oram, só lido, para o PC (13 GB) e do PC para o Vangelis: 198 arquivos, todos com o SHA-256 igual, sem
sobrescrever nenhum.  Pastas e como repor: [zynthian-guia.md](zynthian-guia.md).

- **Virtual JV** (`jv880_juce` de giulioz): o `.so` do Vangelis é idêntico ao do Oram, mas vem desligado no catálogo e com
  `banks.ttl` e `presets.ttl` vazios.  Quem os faz é o `generate_lv2_presets_VirtualJV.py`, do Zynthian, a partir das ROMs em
  `/root/.config/JV880` (confere nome e SHA-1), chamado pelo `regenerate_lv2_presets.sh`.  O `presets.ttl` ficou igual ao do
  Oram byte a byte: 23 bancos, 4372 timbres.
- **Som**: um timbre de cada uma das 126 SoundFonts e de cada um dos 23 bancos do Virtual JV, tocados e gravados: todos
  soam, sem buraco.  O primeiro timbre sorteado do XP-13 (*Dow for Pefm*) ficou mudo; outros quatro do mesmo banco soam.  Nos 149 testes
  houve 5 xruns, que ao repetir não caem sempre no mesmo som: a medida usa um cliente de JACK em Python.

| tocando juntos, sem pausa | xruns | JACK | Pi inteiro | temperatura |
|---|---|---|---|---|
| cada um dos três só, e aos pares, 110 s cada | 0 | 24 a 33% | 17 a 21% | 68 °C |
| XV-3080, Virtual JV e FluidSynth, acordes de 6 notas, 110 s, duas vezes | 0 | até 34% | 21% | 66 °C |
| os três, acordes de 10 notas, 8 min | 0 | até 33% | 22% | 67 °C, sem throttling |
| os três, logo depois de abrir o snapshot: 30 s e 120 s | 4 e 4, de até 2,9 ms, o último aos 70 s | até 66% | 22% | 66 °C |

Na linha de 8 minutos, o XV-3080 usou 35% de um núcleo na conta do sistema, o Virtual JV 34% e o FluidSynth 3%.

**As cópias corrigidas** (2026-12-19): 021 a 028 no banco `001-Oram`, uma para cada um dos oito acima; os originais não mudaram (SHA-256
igual).  Trocas: [zynthian-guia.md](zynthian-guia.md).  Abertas pela interface, cada instrumento tocado e medido, e os ZS3
de 026 e 027 também: todos soam.

- **O LinuxSampler cai** ao carregar `AccurateSalamanderGrand-Z.sfz`, e toca o `jRhodes3d.sfz` mudo.  Com o motor morto, o próximo
  snapshot que usa o LinuxSampler falha (`'>=' not supported between 'NoneType' and 'int'`, no `ls_set_channel`).  Por isso
  nas cópias a chain do piano usa o Sfizz (`SF`), que toca os dois.
- Os valores de Slot E e Slot F são o número da placa SRX (10 = SRX-10), não o do arquivo `EXPnn.bin`.

### O que mudou no código

| mudança | por quê | commit |
|---|---|---|
| `build_pgo.sh` usa o gold só se ele existir | o gcc 14 do Debian 13 não tem `ld.gold` | `24f3c35` |
| `install.sh` baixa os submódulos dos submódulos | o checkout novo não os tinha | `24f3c35` |
| as portas de controle primeiro, no `.ttl` e no `panel.h` | o Vangelis numera os parâmetros das placas (`patch:writable`) a partir do número de controles (commit `05f71cc5` do zynthian-ui).  Com outras portas antes, Slot E e Slot F tomavam os números de Program e Painel VNC, que sumiam das páginas | `81fc107` |
| `build_pgo.sh` compila a `scemu-bench` de novo no fim | a que conta o perfil ficava no lugar, 5 vezes mais lenta | `33dca8d` |
| Panic e Painel VNC viram botões de dois estados | abaixo | `999c130` |

**Panic e Painel VNC**: eram `pprop:trigger`, com um rótulo só.  O Vangelis faz desse controle um de mínimo igual ao máximo
(1), e o toque não mandava nada: o Zynthian só manda um valor que mudou.  Agora são dois `lv2:scalePoint`, os dois "trig",
como o Zynthian mostra um trigger.  O plugin age na subida para 1, põe a porta de volta em 0 e pede à janela do plugin que
diga isso ao Zynthian.  O `jalv` do Zynthian não imprime uma linha igual à anterior, e um segundo 0 do mesmo botão se
perderia.  Por isso a janela devolve 0 e 0,000001, alternados; os dois contam como solto.  Resultado: um toque abre o
painel, o seguinte fecha; Panic age a cada toque.

**Oram**: o código continua o mesmo para os dois; o Oram faz de dois rótulos um controle liga/desliga, como o Vangelis.  O
cartão do Oram não foi ligado para conferir.

### Os testes

Os mesmos critérios das fases do Oram.

| teste | Oram | Vangelis | |
|---|---|---|---|
| a) bancada, 16 partes, 10 min | 40,5% e 37,7%; 99,9% dos blocos até 1672 µs; pior 2616 µs; 0 atrasados | 40,0% e 37,3%; 1728 µs; pior 2306 µs; 0 de 225000 | ok |
| a) os 4 conjuntos pesados, 1 min cada | 0 atrasados | 0, 1, 2 e 0 atrasados; pior bloco 2201 a 3118 µs | ok |
| b) plugin 10 min pesado | 2 xruns no 1º acorde, 0 depois; 40,9% e 37,9%; 62 °C | 1 no 1º acorde, 0 depois; 41,0% e 37,9%; 62 °C, sem throttling | ok |
| c) XV + FluidSynth 10 min | 0 | **1 bloco atrasado** em cada uma de duas rodadas (aos 3,5 s e aos 260 s); 43,4% e 40,2% | causa achada em 2026-12-19, veja "Os atrasos do teste c)" |
| d) 32 trocas de timbre | 1 | 0 a 2 por rodada, uns 1 em 32 | ok |
| e) igual ao Oram, bit a bit | — | 13 de 13 casos | ok |
| f) memória USER e estado | sobrevivem | um patch USER renomeado por SysEx sobrevive a fechar e abrir; timbre, Cutoff e slots voltam (m) | ok |
| g) troca de snapshot | 4,7 a 4,9 s, sem placas | 5,6 a 6,0 s com duas placas, 5,3 a 5,7 s sem; 1 a 3 xruns por troca | mais lento |
| g) ZS3 com troca de timbre | até 0,15 s; 3 xruns em 10 | 0,05 a 0,26 s; 6 xruns em 10 | mais lento |
| h) 3650 timbres e as 6 páginas | ok | ok | ok |
| i) placa pela página | 3,1 a 3,6 s até soar | `placas.conf` escrito 4,6 a 4,7 s depois do giro; 0 xruns em 5 trocas; FluidSynth sem buracos | ok |
| i) placa pela lista | ok | 5,0 s; 1 xrun de 0,1 ms | ok |
| i) slots no snapshot | guardados e voltam | guardados e voltam | ok |
| j) Painel VNC: abrir, editar, fechar | ok | ok, depois da correção dos botões; INC no painel e o Program do Zynthian acompanha | ok |
| j) 5 min aberto e parado | 0 xruns | 0 xruns; 61 °C | ok |
| k) MIDI learn com o botão do teclado | ok | botão do SMK-37 Pro (canal 6, CC 50) no Cutoff, por *Global learn*: −64 a 63 | ok |
| l) nota 60 = C4 | ok | 261 a 262 Hz em 7 timbres (PR, GM e 3 placas) | ok |
| m) 3 reinícios da interface e 1 do aparelho | voltam | voltam as chains, o timbre, Cutoff, slots e o som; a edição não gravada do painel não volta, como na máquina | ok |
| n) estresse 30 min | 1 xrun (corrigido depois); 39% e 37%; 63 °C | 1 xrun de 0,16 ms; 40,5% e 37,7%; 66 °C, sem throttling | limite de c) |
| o) atualização pelo menu | não apaga o XV-3080 | não apaga: os 42 arquivos do XV iguais, o XV segue no catálogo (1333 motores), volta tocando 6 s depois | ok |

- **c)** Um bloco atrasado em cada uma das duas rodadas, com o FluidSynth tocando junto.  No Oram, 0.  Investigado em
  2026-12-19: "Os atrasos do teste c)", no fim.
- **g)** A porta nova do `jalv` aparece aos 0,83 s; o resto é o plugin abrindo e aquecendo.  No Oram a medida foi pela tela,
  antes das placas.
- **O teste dos controles** (`test_controls.py`) passa inteiro com as placas do usuário nos slots (E = 9, F = 8), e também
  com 6 e 3.  Com 12 e 2, ou com os slots vazios, o caso "reverb 0" da Performance PR-A 001 dá 8,7 dB de diferença, contra
  10 pedidos.  O resultado é sempre o mesmo em cada caso: depende das placas, e não da mudança dos botões.
- **k)** Pelo toque: segurar o controle 1 s, *Global learn...*, girar o botão.  O Zynthian adivinha antes se o botão é absoluto
  ou relativo, e com os valores 0 a 24, 55 a 73 e 122 a 127 ainda não sabe: um giro pequeno perto do começo aprende o botão
  mas não move nada.  Um giro inteiro resolve.  Medido depois, com o mesmo CC pela entrada do teclado: CC 0, 64 e 127 dão
  Cutoff −64, 0 e 63, e com −64 a parte do som acima de 2 kHz cai 20 a 34 dB, conforme o timbre.  O botão aprendido
  sobrevive a reiniciar a interface.
- **n)** As falhas de uns 50 ms caem no começo e no fim de cada música: são o tocador de teste entrando e saindo do JACK,
  como no Oram.  Durante a música houve 1, de 0,16 ms, aos 2min12s da primeira; a causa deste não foi vista na hora.  O som
  foi gravado os 30 minutos, sem buraco dentro das músicas.  Memória do `jalv` com a janela já aberta uma vez: de 390 a 410
  MB.
- **o)** Sem versão nova, o item *Update Software* some do menu *Admin* da tela (só aparece com o ↻ na barra).  Rodou o mesmo
  script pelo menu do webconf (*Software Update*, em `/sw-update`): 35 s, nenhuma receita nova, o catálogo refeito e a
  interface reiniciada.  Comparado com a cópia de antes (`/root/backup-roland-xv/2026-12-18/antes-do-teste-o`): 42 de 42
  arquivos iguais (o bundle, os presets e `roland-xv/`), o XV na mesma linha do catálogo, mesmo timbre, Cutoff e slots, e
  o som.  Depois, o `install.sh` disse "Já instalado e em dia".

### Os atrasos do teste c): o que os causa (2026-12-19)

Medido com o rastro do próprio kernel (`/sys/kernel/tracing`: `compaction`, `sched_switch`) ao lado dos atrasos.  São três coisas:

**1. A arrumação da memória pelo Linux (`kcompactd`).**  É a que estala numa carga comum.  Depois que muita coisa é lida do
cartão (abrir um snapshot, uma SoundFont), o kernel junta os pedaços livres da memória de tempos em tempos (a cada 33 s, nestas
medidas), e quem usa uma página que está mudando de lugar espera.  Uma passada durou até 28 ms; um buffer de 128 dura 2,7 ms.
Com `vm.compaction_proactiveness` em 20 (como vem) e em 0, alternados, três rodadas de cada:

| teste | em 20 | em 0 |
|---|---|---|
| `scemu-bench`, 127 vozes, 75 s, logo depois de abrir | 3, 4 e 3 atrasos, o pior de 22 ms; 9 dos 10 na hora de uma arrumação | 0, 0 e 0 |
| o XV-3080 do próprio Zynthian, acordes de 10 notas, 75 s | 1, 2 e 2 xruns, o pior de 10 ms; todos na hora de uma arrumação | 0, 0 e 0 |
| o mesmo com buffer de 256 (`jack_bufsize`) | 1, 0 e 1 xruns, o pior de 6,7 ms | 0 (uma rodada, com as consultas de 2.) |

**O buffer de 256 não resolve**: a arrumação dura mais do que ele.

**2. A consulta de atualizações do Zynthian.**  Uma vez por hora, contada da partida, e ao abrir o menu *Admin*, o zynthian-ui
roda o `git` nos cinco repositórios dele, por uns 2,3 s (`check_for_updates`; o código do Oram também tem).  O atraso aos 260 s
de 2026-12-18 foi no meio de uma: o registro de processos mostra o `git-remote-http` naquele segundo.  Provocada de propósito,
com 127 vozes e o FluidSynth, dá de 23 a 41 atrasos por consulta; com buffer de 256, menos, mas ainda dá.  No XV-3080 do
próprio Zynthian, com acordes de 10 notas, 8 consultas não deram nenhum xrun.  Não há ajuste para desligá-la.

**3. Falta de folga no pior caso.**  O teste c) de novo, 10 min com 127 vozes e o FluidSynth, agora com a arrumação desligada: nos
492 s antes das consultas, 7 atrasos, todos pequenos (o pior de 2,83 ms para um prazo de 2,67).  Com ela ligada, em 292 s,
foram 15, um deles de 104 ms.

O atraso aos 3,5 s de 2026-12-18 caiu no começo da música; a causa exata dele não foi vista.

**Estado: aplicado em 2026-12-20**, com o sim do Anderson.  O remédio para 1. é um arquivo próprio,
`/etc/sysctl.d/90-roland-xv.conf`, com `vm.compaction_proactiveness = 0`; não é arquivo do Zynthian.  Depois de reiniciar o
aparelho o valor ficou em 0, e o XV-3080 do próprio Zynthian, tocado logo depois de abrir (75 s, 75 s e 240 s, acordes de 10
notas), não deu nenhum xrun nem houve arrumação.  Falta ver se uma atualização do Zynthian o mantém, e o uso por muitas horas
seguidas.  Num cartão novo é preciso criá-lo de novo.  Para desfazer: apagar o arquivo e reiniciar.


## Setlist: 16 sons por página, troca sem corte (feito em 2026-12-23, no Vangelis)

O uso está no [guia](zynthian-guia.md#setlist-páginas-de-16-sons-com-troca-sem-corte).  O código está em `zynthian/setlist`.

### Como entra sem mudar o Zynthian

Ao iniciar, antes de montar as telas, o zynthian-ui importa todo módulo que está em `zyngine/ctrldev_user`, a pasta dos drivers
de controladores do usuário, que aponta para `zynthian-my-data/ctrldev`.  `roland_setlist.py` está lá e não controla nada
(`dev_ids = []`): acrescenta a tela `setlist` e troca o botão *MIDI Player* do Main Menu.  Nenhum arquivo do Zynthian é editado,
então não há patch para reaplicar.

- O link `ctrldev_user` some numa atualização (`git clean`).  Um drop-in do systemd,
  `/etc/systemd/system/zynthian.service.d/roland-setlist.conf`, o refaz a cada partida da interface (`link.sh`).
- `fits.py` lê o código do Zynthian, sem executar, e confere se tudo o que o Setlist usa ainda existe.  Rodam-no o instalador e
  o próprio carregador.  Se algo falta, o Setlist não entra, o motivo vai para o log, e o Zynthian abre como sempre.
- O MIDI Player não tinha outro caminho pela tela de toque.  Ele abre segurando o dedo no botão *Start MIDI Recording*.

### O caminho das notas

```
teclado > setlist.c (cliente JACK "Setlist") > entradas 22 e 23 do roteador do Zynthian > chains do Setlist
```

- As chains do Setlist (nome começando com ♪) não ouvem o teclado diretamente: só as entradas 22 (XV-3080) e 23 (os outros,
  um canal por som).
- `setlist.c` guarda onde cada tecla foi apertada e onde cada pedal (64, 66, 67, 69) foi abaixado, e é lá que os solta.  Trocar
  de quadro não manda nada a ninguém: só muda o destino da próxima tecla.
- **Nota em dobro**: o SMK-37 Pro manda tudo igual por duas portas USB (*Private* e *Master*), com até 0,02 ms de diferença, e
  cada tecla tocava o som duas vezes (gravado com o teclado do Anderson: 46 toques, 92 notas no FluidSynth).  `setlist.c`
  ignora a mesma nota, com a mesma força, a menos de 5 ms da primeira e sem ter sido solta entre as duas.
- **Teclado que sai da USB com uma tecla apertada**: o "soltar" nunca chega, e a nota ficava presa.  Quando uma porta sai da
  entrada do Setlist, ele solta tudo, de todos os teclados.  Medido com o SMK-37 Pro desligado da USB por software: 1,2 s, que é
  o tempo que o JACK leva para notar.  O caso apareceu no teste do Anderson: um Si preso depois de uma queda da USB.
- Todos os timbres do XV-3080 de uma página são partes de uma Performance (até 16) numa instância só.  Os outros motores têm
  uma chain por som.  Uma página reaproveita as chains da anterior.
- Uma parte soa como o mesmo timbre em modo Patch com nível 100, saída no próprio MFX e as três fontes de efeito (MFX, chorus,
  reverb) na própria parte: correlação de 0,998 a 1,000 em 8 timbres; um deles saiu 5,4 dB acima dos outros.  As fontes são
  uma só para a máquina, e por isso acompanham o quadro escolhido, trocadas só com o XV-3080 sem notas.

### Os núcleos

Com a página cheia (XV-3080, três Virtual JV, FluidSynth e Sfizz), acordes de 8 notas com pedal e mais 6 notas por cima davam de 0
a 15 xruns em 14 s, sem nenhuma troca de quadro.  Trocar de quadro sem tocar: 0.  Um dos outros motores pegava o núcleo de uma
das duas threads do XV-3080.  O Setlist agora dá ao XV-3080 os núcleos 2 e 3, e aos outros o 0 e o 1 (`_cores`): 0 xruns na mesma
música.  Com mais de 6 outros motores, todos dividem os quatro.

### As falhas de áudio, e o que as causava

Medido na página cheia, com acordes de 8 notas, pedal, mais 6 notas por cima a cada 2 s e uma troca de quadro a cada 1,7 s: muito
mais do que se toca.

| causa | remédio | efeito |
|---|---|---|
| o primeiro uso de cada timbre e dos efeitos dele: o plugin traduz o código na hora | o Setlist toca cada timbre em silêncio, com o fader da chain em 0, enquanto o resto da página carrega (`_warm_up`) | 10 falhas na primeira passada por 10 quadros, antes; 2 depois |
| a troca das fontes de efeito: o JIT recompila o programa a cada escrita.  Com as fontes paradas, 0 e 1 falha por minuto; trocando, 5, 9 e 10 | o plugin guarda os pedaços compilados e reusa o que volta (`xp_parts` em `src/dsp/xp.c`, só na máquina em dois núcleos) | ver os testes |
| os outros motores no núcleo do XV-3080 | dois núcleos só para ele | acima |

Com o cache de pedaços o som é idêntico: o mesmo `fx.mid` de 30 s, com 40 trocas de efeito, deu o mesmo arquivo WAV, byte a byte.
Com buffer de 256 em vez de 128, antes do cache, a mesma música deu 0 e 1 falha.  Ficou em 128.

### Os testes

- **a) A tela**: foto da tela ao lado da simulação aprovada, com o mesmo quadro escolhido: 1,0% de pixels diferentes na grade, no
  texto dos três timbres substituídos.  A comparação é da página 1; a página 2 e o modo Editar foram conferidos a olho.
  Depois, a pedido do Anderson, as letras aumentaram (versão "Letras maiores" da simulação).  Desenhadas com os mesmos nomes da
  simulação, as páginas 1 e 2 diferem dela só na borda das letras (0,09% dos pixels com diferença grande, fora o canto do botão
  *Simular pedal*, que só existe na simulação).  O modo Editar usa os mesmos tamanhos; onde a simulação não o mostra, a
  conferência foi a olho.  O teste c) foi repetido com a tela nova: os nove casos certos, 0 falhas com troca e 1 sem troca.
- **b) O Main Menu**: *Setlist* no lugar do *MIDI Player*, com ícone no mesmo traço; abre, e a casa volta ao Main Menu.
- **c) Sem corte** (`nocut.py`): acorde preso no som A, toque de dedo no quadro B, acorde novo.  Nove casos: XV→XV com tecla e com
  pedal, XV→JV, SF2→XV, SF2→SF2, camada→XV, split→JV, JV→camada, SFZ→SF2.  Em todos: nada enviado a ninguém na hora da troca,
  0 ms de silêncio no som A, mesmo nível de quando não se troca (a menos da batida natural do timbre), e o acorde novo só no
  som B.  0 xruns.
- **d) Página cheia**: abaixo.
- **e) Modo Editar**, por toques na tela: nome, volume, oitava, trocar o som, camada, split, ponto de divisão (− e última
  tecla), mover, trocar, tirar; páginas e bancos criados, renomeados, movidos, apagados; Cancelar, Salvar, a pergunta ao sair
  com mudanças, a recusa da terceira placa SRX.  Depois de reiniciar a interface, o arquivo é igual e a página volta sozinha.
- **f) Atualização do Zynthian**: **não feito**: falta o sim do Anderson.  O que foi conferido: o instalador rodado de novo não muda nada,
  o link apagado é refeito pelo drop-in, e, quando `fits.py` não achou uma função (por erro nele mesmo, já corrigido), o
  instalador avisou, não forçou nada e deixou o que estava.
- **g) O resto do Zynthian**: *Fechar o Setlist* trouxe de volta as quatro chains de antes; um snapshot do banco Oram abriu por cima, com o
  misturador e a tela de ZS3 normais; o Setlist reabriu depois com os 15 sons nos níveis certos; os arquivos dos snapshots
  ficaram iguais (SHA-256).  `git status` do zynthian-ui: só `?? zyngine/ctrldev_user`.

**Com o teclado do Anderson** (SMK-37 Pro, 2026-12-23), por ele, de ouvido, um passo de cada vez, todos aprovados:

- acorde segurado em Rhodes Louvor, nota nova em Cordas Igreja; acorde no pedal em Piano Abertura, nota nova em Coral MS50;
- Culto Domingo → Ensaio Coral → Culto Domingo;
- modo Editar: som posto num quadro vazio e Cancelar (o arquivo ficou igual); outro som (sax) e Salvar, que continuou lá
  depois de ir a Culto Domingo e voltar;
- uma tecla segurada e o cabo tirado: a nota parou e, com o cabo de volta, o teclado tocou.

Nesses testes apareceram a nota presa e a nota em dobro, corrigidas (*O caminho das notas*, acima).  Desligar o SMK-37 Pro por
software (`authorized` do sysfs) o deixou reconhecido, mas mudo, até um `usbreset 4353:b64b`: não usar.  As poucas falhas de áudio
registradas vieram quase todas com uma página carregando, quando já há silêncio.

**d) Página cheia, com troca de quadro**, biblioteca final (PGO), depois de carregar.  "Culto": acorde de três notas e baixo, melodia
por cima, pedal, uma troca a cada 8 s.  "Pesado": acordes de 8 notas e mais 6, uma troca a cada 1,7 s.

| buffer | música | tempo | trocas | falhas |
|---|---|---|---|---|
| 128 | culto, antes da compilação final | 10 min | 74 | 1 |
| 128 | culto | 10 min | 74 | **5** |
| 128 | culto, sem trocar de quadro | 7 min | 0 | 0 |
| 128 | pesado, antes da compilação final | 3 × 55 s | 93 | 7, 9 e 6 |
| 128 | pesado | 55 s | 31 | 3 |
| 256 | culto | 10 min | 74 | **0** |
| 256 | pesado | 55 s | 31 | 0 |

Com 128, que é o do Zynthian, **o pedido de 0 falhas em 10 minutos não é cumprido**.  Os atrasos foram de 85 a 197 µs num bloco de
2667 µs, todos a mais de 2 s de uma troca.  Com 256 é cumprido, ao custo de uns 3 a 5 ms a mais entre a tecla e o som (calculado, não
medido).  O Anderson escolheu ficar em 128: o atraso atrapalha tocar piano.  Temperatura de 62 a 68 °C, sem redução de velocidade; processador: XV-3080
47%, cada Virtual JV 25%.

**A tentativa de reduzir as falhas com 128** (2026-12-23, uma hora, sem resultado; nada ficou no aparelho).  Sondas no JACK medem
em que ponto dos 2667 µs do bloco cada motor termina.  Música "pesada", duas rodadas de 55 s cada:

| versão | falhas | blocos em que o XV-3080 passou de 2300 µs |
|---|---|---|
| como está | 0 e 3 | 4 e 9 |
| plugin que refaz só a parte do programa de efeitos que mudou | 0 e 3 | 9 e 11 |
| a interface fora dos núcleos 2 e 3 | 6 e 1 | 9 e 6 |

- Em todos os piores blocos examinados quem atrasa é o XV-3080; o Virtual JV mais lento quase nunca passou de 2000 µs.
- Muitos deles caem nos milissegundos em que os efeitos trocam; outros, em acordes sem troca de efeito.
- O plugin novo dava o mesmo WAV, byte a byte, e na bancada gastava menos da metade do tempo extra com o programa de efeitos.
  Tocando, não fez diferença: a causa principal é outra, e não foi achada.  A mudança não entrou no código.

**Sons errados, em silêncio** (corrigido).  Num XV-3080 recém-aberto, o Setlist mandava as placas e os timbres antes de a máquina
do plugin terminar de iniciar, e eles se perdiam: ou a página não carregava, ou carregava com timbres errados sem aviso.  O
plugin escreve `roland-xv3080: ready` quando está pronto; o Setlist agora espera essa linha (`hear_ready`).  Uma página que não
carrega fica com o motivo na tela, em vermelho.

Achado no caminho: o Virtual JV com um timbre de placa de expansão (*RD500: Soft Pad*), reaberto pelo próprio Zynthian ao
iniciar, ficou mudo em todas as partidas, mesmo recebendo o timbre de novo.  Aberto depois, toca.  O Setlist refaz as chains
do Virtual JV ao iniciar.  Num snapshot seu com esse tipo de timbre, isso pode acontecer fora do Setlist (não testado).

| troca de página | tempo em silêncio |
|---|---|
| Culto Domingo → Ensaio Coral | 1,8 s |
| Ensaio Coral → Culto Domingo | 7,5 s |
| a primeira, com o que estava aberto antes | 29 s |
| reabrir, depois de *Fechar o Setlist* ou de um snapshot | 19 a 22 s |
| ao iniciar a interface, sozinha | 10 s depois da tela |
