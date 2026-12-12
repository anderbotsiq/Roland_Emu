# SoundCarcass no macOS — XV-3080

Versão 1.0.0

Esta é a versão para Mac do [sound-carcass](https://github.com/superctr/sound-carcass) (scemu), de Ian Karlsson
(superctr). O firmware original do aparelho roda numa CPU SH-2 emulada, junto com os chips de som XV — por isso
o som é o do aparelho, e por isso **você precisa das ROMs dele** (não vêm junto, veja abaixo).

O plugin vem em três formatos:

| Instrumento | CLAP | VST3 | AU (tipo / subtipo / fabricante) |
|---|---|---|---|
| SoundCarcass XV-3080 | `SoundCarcass XV-3080.clap` | `SoundCarcass XV-3080.vst3` | `aumu` / `X308` / `ScEm` |

No DAW o fabricante aparece como **SoundCarcass Mac**. O id é `com.anderbotsiq.scemu.xv3080` (os
bundles levam `.clap`, `.vst3` ou `.auv2` no fim do identificador).

Até a v0.3.0 o pacote trazia também os plugins XV-5080 e Fantom FA-76. Desde a v0.4.0 ele traz só o XV-3080, e o
instalador tira os outros dois do Mac. Quem quiser os três pode compilá-los (veja [Compilar](#compilar-para-desenvolvedores)).

Também vêm o **scgui.app** (o player sozinho, sem DAW, com placa de som e MIDI do Mac, que também toca os outros
aparelhos do scemu: SC-55, SC-88 etc.) e o `scemu-cli` (renderiza
MIDI em WAV pela linha de comando).

Requisitos: macOS 11 (Big Sur) ou mais novo, Mac com Apple Silicon (M1, M2, ...) ou Intel.

## Testado

A versão 1.0.0 foi aprovada num Mac de verdade (MacBook Air M3, Ableton Live 12.4.16), com as ROMs do **XV-3080**:

- **Instalador:** instala o XV-3080 e remove os plugins XV-5080 e Fantom das versões antigas.
- **Live:** depois do Rescan aparece só o SoundCarcass XV-3080.
- **AU e VST3:** painel, editor e som OK. (No Live, o VST3 pede "Use VST3 Plug-In System Folders" ligado, veja abaixo.)
- **Projeto:** salvar, fechar o Live e reabrir volta com o patch escolhido.
- **Exportar áudio (render):** OK.
- **Duas instâncias ao mesmo tempo:** OK.
- **Janela do plugin:** fechar e reabrir funciona.
- **Expansões:** as JUNO-DS EXP-01 a EXP-10 originais e as SR-JV80 tocam.
- **Salvar como padrão:** um projeto novo já abre com as placas do padrão, sem ter salvo o anterior.
- **VALUE e VOLUME:** o clique no VALUE abre a lista de sons e arrastar só gira; o clique no VOLUME toca o Phrase
  Preview.
- **scgui.app:** o XV-3080 dá boot; painel e som OK.

## Baixar

- **Versão publicada:** página *Releases* do repositório → baixe `Roland_Emu-<versão>.zip`. (O
  `Roland_Emu-dSYM-...zip` ao lado traz só os símbolos para analisar travamentos: não é preciso para usar.)
- **Build mais recente:** aba *Actions* → workflow **macOS** → a execução mais recente com ✓ verde → no fim da página,
  em *Artifacts*, baixe `Roland_Emu-<commit>`. (É preciso estar logado no GitHub. Esse download vem como um zip
  *dentro* de outro zip: abra os dois.)

No Finder, dê dois cliques no zip: aparece a pasta **Roland_Emu**.

## Instalar

1. Abra o **Terminal** (Aplicativos › Utilitários › Terminal).
2. Digite `bash ` (com um espaço no fim), **arraste o arquivo `install-macos.sh`** da pasta Roland_Emu para a janela
   do Terminal e aperte Enter. Fica assim:

   ```
   bash /Users/voce/Downloads/Roland_Emu/install-macos.sh
   ```

O script copia os plugins para a sua pasta de usuário (sem pedir senha), tira a "quarentena" que o macOS põe em
arquivos baixados, refaz a assinatura local e avisa o sistema que há AUs novos. Se encontrar os plugins XV-5080 e
Fantom de uma versão antiga, ele os remove e diz quais removeu:

| Formato | Vai para |
|---|---|
| CLAP | `~/Library/Audio/Plug-Ins/CLAP/` |
| VST3 | `~/Library/Audio/Plug-Ins/VST3/` |
| AU | `~/Library/Audio/Plug-Ins/Components/` |
| scgui.app | `~/Applications/` |

Para remover: `bash install-macos.sh --remove`.

> Por que um script? Os plugins não são assinados com um certificado pago da Apple. Sem tirar a quarentena, o macOS
> diz que o plugin "está danificado" ou simplesmente não o carrega. O script faz isso só nos arquivos deste pacote.

## ROMs

As ROMs **não** vêm no pacote nem no repositório. Elas são reconhecidas **pelo conteúdo (CRC)**, não pelo nome do
arquivo: pode ser zip do MAME ou arquivos soltos. Coloque-as em **`~/.mame/roms`** (o instalador cria a pasta;
`open ~/.mame/roms` no Terminal abre no Finder), ou escolha outra pasta no plugin em **MACHINE › ROM SETS**.

| Aparelho | Programa | CPU ROM | Ondas |
|---|---|---|---|
| XV-3080 | program flash 1.11 (`4d5b2473`) | IC3 (`b9f76b27`) | IC26 `528aad5b` + IC29 `17163f60` |

As ondas também podem ser **um arquivo único de 32 MiB já "descrambled"** (`34e32c1a`) — é o que os plugins XV do
Roland Cloud trazem, e o `xv3080rom_ver001.bin` do MAME. Detalhes em [roms.md](roms.md).

Sem ROMs o plugin abre, mostra o que está faltando na página MACHINE e fica mudo — é o esperado.

## Expansões

O XV-3080 aceita quatro placas **SR-JV80** (2 a 8 MB, slots A a D) e duas **SRX** (32 MB, slots E e F), escolhidas em
**MACHINE › Hardware › WAVE EXPANSION** (depois de escolher, clique em **APPLY**).
Elas também não vêm no pacote. Cada placa precisa do slot do seu tipo.

**Expansões do JUNO-DS (EXP-01 a EXP-10):** são placas SRX e entram nos slots SRX, com os arquivos como a Roland os
distribui. Os EXP-01, 02 e 03 trazem um número de placa novo (18, 17 e 19), mas os seus patches procuram a placa
antiga (8, 7 e 9), e por isso ficavam mudos. Desde a v0.3.0 o emulador reconhece esses três pelo conteúdo e corrige o
número **só na cópia em memória**: o arquivo não muda.

| Arquivo | Aparece como |
|---|---|
| EXP-01 | SRX-08 Platinum Trax (JUNO-DS EXP-01) |
| EXP-02 | SRX-07 Ultimate Keys (JUNO-DS EXP-02) |
| EXP-03 | SRX-09 World Collection (JUNO-DS EXP-03) |

- Não use um deles junto com a SRX verdadeira de mesmo número (por exemplo, EXP-01 e SRX-08): para o aparelho, as
  duas seriam a mesma placa.
- Alguns patches do EXP-01 e do EXP-02 pedem ondas que não existem no arquivo. Esses ficam mudos ou perdem parte do
  som (cerca de 20 ficam mudos no EXP-02).
- Um projeto salvo numa versão anterior com um desses três instalado dá boot de novo ao abrir, com a memória do
  aparelho (patches de usuário) mantida.

## Padrão para novas instâncias

As placas escolhidas ficam guardadas **no projeto** do DAW. Para que toda instância nova já comece com elas, use a seção
**PADRÃO PARA NOVAS INSTÂNCIAS** em **MACHINE › Hardware**:

- **Salvar como padrão:** guarda as placas e as opções desta página. Toda instância nova do plugin começa assim, mesmo
  num projeto novo e sem salvar nada.
- **Guardar também a memória USER:** se escolher "Sim", o padrão leva junto os patches, performances e ritmos USER e os
  ajustes SYSTEM, como estão naquele momento.
- **Voltar ao padrão de fábrica:** apaga o seu padrão. As novas instâncias voltam a começar sem placas. A instância
  aberta não muda.

A página mostra qual padrão está em uso e as placas dele. **Um projeto salvo sempre usa as suas próprias placas:** o
padrão nunca muda um projeto.

As placas são reconhecidas pelo conteúdo. Se o arquivo mudar de nome, ou de lugar dentro da pasta das placas, ele é
achado de novo. Se não for achado, a página avisa qual falta e a instância começa sem ela.

O padrão fica em `~/.config/scemu/plugin-default-xv3080.conf` (e a memória USER em `plugin-default-xv3080.nvram`). São
arquivos seus: o instalador não mexe neles.

## VALUE e VOLUME

| Gesto | VALUE | VOLUME |
|---|---|---|
| Clique (mouse, trackpad ou toque leve) | Lista de sons (a tela FAVORITE Select / LIST, como no aparelho) | Phrase Preview: toca por 2 segundos; outro clique para antes |
| Segurar parado | Lista de sons, ao soltar | Phrase Preview enquanto segurar |
| Arrastar para cima ou para baixo, ou rolar | gira | gira |

Um tremor de até 5 pixels ainda conta como clique. O atalho Shift+vírgula continua abrindo a mesma lista.

## Usar no DAW

- **Logic Pro / GarageBand:** só AU. Logic › Configurações › Plug-in Manager mostra se o AU passou na validação;
  se aparecer "falhou", use *Reset & Rescan Selection*.
- **Reaper:** CLAP, VST3 ou AU (prefira o CLAP).
- **Ableton Live:** AU ou VST3. Em Settings › Plug-Ins, ligue **"Use Audio Units"** para o AU. Para o VST3
  aparecer, ligue **"Use VST3 Plug-In System Folders"** e clique em **Rescan**.
- **Bitwig:** CLAP.

A janela do plugin é o editor completo do scgui. A primeira inicialização do aparelho demora alguns segundos (o
firmware dá boot como no hardware real).

**Saídas:** o par estéreo principal (OUTPUT A) sempre existe; as demais saídas do aparelho aparecem como barramentos
estéreo auxiliares, no AU, no VST3 e no CLAP:

| Instrumento | Barramentos |
|---|---|
| XV-3080 | OUTPUT A (MIX), B, C |

Em DAWs que só usam a saída principal, tudo o que o aparelho manda para a mix sai por ela.

**MIDI:** notas, CCs, program change e SysEx entram pelos três formatos. Se o DAW entrega SysEx a um plugin AU ou
VST3 depende do DAW (o Logic, por exemplo, filtra SysEx em muitas situações). Para SysEx confiável (editores
externos, dumps), use o **CLAP** ou o **scgui.app** com uma porta MIDI.

## JIT × interpretador

Para ser rápido, o emulador gera código de máquina em tempo real (JIT). O macOS só permite isso a programas com a
permissão `com.apple.security.cs.allow-jit` (ou sem o "Hardened Runtime"). Os DAWs comuns permitem.

Se o DAW **não** permitir:

- o plugin percebe sozinho e passa a CPU SH-2 para o **interpretador** (bem mais lento), e registra um aviso no log
  do DAW;
- **mas o DSP de efeitos/mixagem do XV só existe em versão JIT**: sem JIT o XV-3080 fica **mudo**.
  A página MACHINE › CPU mostra *"This host does not let the plugin make code (JIT)"* nesse caso. A solução é usar
  outro DAW (ou o scgui.app).

Você também pode forçar o interpretador (para testes) na página **MACHINE › CPU** (opção salva no projeto) ou
abrindo o DAW com a variável de ambiente `SCEMU_SH2_INTERPRETER=1`.

## Problemas conhecidos

- **"Não pode ser aberto porque o desenvolvedor não pode ser verificado" / "está danificado":** rode o
  `install-macos.sh` de novo (ele tira a quarentena). Para o scgui.app: clique com o botão direito › Abrir.
- **O DAW não lista os AUs:** rode `killall -9 AudioComponentRegistrar` no Terminal e reabra o DAW. No Terminal,
  `auval -a | grep ScEm` deve listar o XV-3080.
- **Mac Intel:** o pacote é Universal (Apple Silicon + Intel). O JIT funciona nos dois; ainda assim o teste real em
  Intel é menos frequente que em Apple Silicon.
- **Arrastar arquivos para a janela:** funciona, mas o realce de "aceito/recusado" durante o arraste pode não
  acompanhar o cursor no Mac.
- **Travou ou fechou sozinho:** abra o app **Console** › *Relatórios de Falhas* (Crash Reports), procure pelo nome
  do DAW ou "SoundCarcass" e mande o relatório.

## Solução de problemas da janela do plugin

**Onde fica o log.** O plugin grava um log curto em `~/Library/Logs/SoundCarcass/plugin.log`. Ele traz a versão, o
DAW, o modo de apresentação escolhido e por quê, e as falhas (OpenGL, ROMs, troca forçada de modo). Quando passa de
1 MB, o arquivo vira `plugin.log.1` e começa outro. Para abrir a pasta, rode no Terminal:

```
open ~/Library/Logs/SoundCarcass
```

**Log detalhado** (cada pedido do DAW, onde a view está na janela, os desenhos do OpenGL). Crie o arquivo
`debug-log` e reabra a janela do plugin:

```
touch ~/Library/Logs/SoundCarcass/debug-log
```

Para voltar ao log curto: `rm ~/Library/Logs/SoundCarcass/debug-log`. A variável de ambiente `SCEMU_GUI_DEBUG=1`
faz o mesmo. Para desligar o log de vez, rode o DAW com `SCEMU_PLUGIN_LOG=0`.

**Janela vazia (cinza ou branca): o modo de apresentação.** É como o painel chega à tela dentro do DAW. Há três:

- `classic`: o caminho do scgui (NSOpenGLView com troca de buffer). Foi o que funcionou no M3 com o Live.
- `layer`: uma camada OpenGL própria (CAOpenGLLayer).
- `blit`: desenha fora da tela e mostra como imagem. É mais pesado (até 30 quadros/s), mas não depende de como o DAW
  mostra o OpenGL.

Sem escolha, o plugin decide sozinho: `classic` quando nenhuma view acima dele usa camada (o caso do Live), `layer`
quando alguma usa. Se a janela ficar vazia num DAW, force um modo de cada vez, gravando o nome no arquivo
`gui-mode`, e feche e reabra a janela do plugin:

```
echo layer > ~/Library/Logs/SoundCarcass/gui-mode
```

```
echo blit > ~/Library/Logs/SoundCarcass/gui-mode
```

Para voltar ao automático: `rm ~/Library/Logs/SoundCarcass/gui-mode`. A variável `SCEMU_GUI_MODE` (`classic`,
`layer` ou `blit`) faz o mesmo.

**Teste de cor.** Crie o arquivo `debug-gui` e reabra o plugin:

```
touch ~/Library/Logs/SoundCarcass/debug-gui
```

- janela **magenta**: o OpenGL desenha, mas o painel não pinta;
- janela **cinza**: nenhum desenho chega à view.

Para desligar o teste: `rm ~/Library/Logs/SoundCarcass/debug-gui`.

## Compilar (para desenvolvedores)

O CI do GitHub (`.github/workflows/macos.yml`) compila tudo num runner macOS. Localmente, num Mac com Xcode
Command Line Tools, CMake e Ninja:

```
git clone --recursive https://github.com/anderbotsiq/Roland_Emu
cd Roland_Emu
bash scripts/bootstrap-macos.sh        # aplica patches/ nos submódulos (idempotente)
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64"
cmake --build build
```

Os bundles saem em `build/plugins/`. A Release do CI compila com `-O2 -g`, separa os símbolos com `dsymutil`
(o zip `Roland_Emu-dSYM`) e tira-os dos binários com `strip -S -x`. Nos plugins, os arquivos do editor (painéis,
mapas e scripts) ficam uma vez só em `Contents/Resources/editor.pak`, e não dentro do binário de cada arquitetura. O clap-wrapper (v0.18.0), o VST3 SDK e o AudioUnitSDK são baixados na
configuração; `-DSCEMU_MAC_WRAPPERS=OFF` gera só os CLAPs, sem baixar nada. Só o XV-3080 é
compilado como plugin. Para fazer também os outros dois, configure com `"-DSCEMU_MAC_MODELS=xv3080;xv5080;fantom"` (o CI
confere que o pacote traz só o XV-3080: ajuste lá também).

## Créditos e licenças

sound-carcass/scemu: © Ian Karlsson (superctr), licença BSD-3-Clause (arquivo `LICENSE`). A camada macOS deste
repositório segue a mesma licença. A página ABOUT do plugin lista todas as bibliotecas incluídas e suas licenças,
entre elas [clap-wrapper](https://github.com/free-audio/clap-wrapper) (MIT), o VST3 SDK da Steinberg (MIT) e o
AudioUnitSDK da Apple (Apache 2.0). VST é marca registrada da Steinberg Media Technologies GmbH. Roland, XV-3080,
XV-5080 e Fantom são marcas da Roland Corporation; este projeto não tem relação com a Roland.
