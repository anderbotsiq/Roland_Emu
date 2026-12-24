# Guia de uso: Roland XV-3080 no Zynthian

Para quem vai tocar.  As medições e os detalhes técnicos estão em [zynthian.md](zynthian.md).

Feito e testado num Zynthian Oram (`oram-2601.1`) com Raspberry Pi 5, só com a tela de toque, e depois no Vangelis
(`vangelis-2612.2`, veja [abaixo](#zynthian-vangelis)).  Precisa das suas ROMs do XV-3080: nenhuma vem no projeto.

## Tocar

1. Na tela do Zynthian, crie uma chain de instrumento: **Add Instrument Chain > Synth > Roland XV-3080**.
2. Escolha o canal MIDI do seu teclado.
3. Escolha o banco (*Patch PR-A*, *Patch USER*, *Performance*...) e o timbre.

O instrumento leva uns 5 segundos para ficar pronto.  Se estava aberto quando o aparelho foi desligado pelo menu, volta
sozinho ao ligar.  Para mantê-lo, **salve um snapshot** (ZS3/SHOT).

## Os controles na tela

As páginas são *Principal*, *Timbre*, *Expressão*, *Sistema*, *Expansões* e *Banco e programa*.

- **O nome da página tem de estar em vermelho.**  Em cinza, o Zynthian ignora os toques nos controles.  **SEL/YES** troca
  de um para o outro.
- **MIDI Learn**: segure o dedo no quadro do controle por 1 segundo, toque em *Chain learn ...* e gire o botão do seu
  teclado.  Para guardar a ligação, salve um snapshot.
- **Panic**, em *Sistema*, cala as notas presas.

## Trocar de som ao vivo

| jeito | o som para? (Oram) | (Vangelis) |
|---|---|---|
| ZS3 (cenas dentro do mesmo snapshot), ou outro timbre da lista | não, ou no máximo 0,15 s | no máximo 0,26 s |
| outro snapshot | sim, uns 5 segundos | sim, uns 6 segundos |

Ao vivo, prefira ZS3.  Trocas de timbre muito seguidas podem dar um estalo curto.

## As placas SRX (expansões)

Como no XV-3080 de verdade, são dois slots, **E** e **F**: duas placas tocam de cada vez.

1. Ponha os arquivos das placas em `/zynthian/zynthian-my-data/files/roland-xv/xv3080/srx/` e rode o
   `install.sh` (veja abaixo), para os timbres delas entrarem na lista.
2. Na página **Expansões**, gire o controle **Slot E** ou **Slot F** até o nome da placa.  *Vazio* deixa o slot sem placa.
3. Ou escolha direto um timbre de qualquer placa na lista de bancos (*SRX-08 Platinum Trax*...): se ela não estiver num
   slot, entra sozinha, no slot vazio ou no lugar da que foi trocada há mais tempo.

**Trocar de placa deixa o XV-3080 mudo por uns 3 a 5 segundos.**  Os outros instrumentos continuam tocando.  Depois ele volta
no mesmo timbre.

Para tocar ao vivo, faça **um snapshot para cada par de placas**.  Dentro dele, use ZS3 só com timbres das duas placas que
estão nos slots: aí a troca é na hora.  O snapshot e o ZS3 guardam as placas escolhidas.

Alguns timbres do SRX-07 (os últimos da lista, como o 470 e o 475) ficam mudos: o arquivo dessa placa não tem as ondas que
eles pedem.

## O painel completo, no navegador

**Abra o painel para editar, feche para tocar.**

1. No Zynthian, página **Sistema** (em vermelho), toque rápido em **Painel VNC**.
2. No PC ou no celular, abra `http://zynthian.local:6081/vnc.html`, **Connect**, com a senha do webconf.
3. O mesmo botão fecha o painel.

No VALUE, gire a rodinha do mouse.  Clicar nele abre a lista de favoritos; **EXIT** volta.

**O que fica guardado:**

| o que você mudou | onde fica |
|---|---|
| o timbre escolhido, o volume e os controles da tela | no snapshot |
| um patch editado no painel | só até trocar de timbre; use **WRITE** para gravar num patch USER |
| os patches USER e os ajustes do aparelho | na memória da XV, que é uma só para todos os snapshots |

## Setlist: páginas de 16 sons, com troca sem corte

No **Main Menu**, o botão **Setlist** fica no lugar do *MIDI Player*.  (O MIDI Player continua lá: **segure o dedo** no botão
*Start MIDI Recording*.)

- **Tocar**: um toque num quadro escolhe o som.  O que você está segurando, com a tecla ou com o pedal, continua no som
  anterior até soltar; a próxima tecla já sai no novo.  Enquanto o anterior ainda soa, aparece embaixo, à esquerda, *Ainda
  soando* e o nome dele.  Um nome que não cabe no lugar termina em reticências (…), aqui e nos quadros.
- **Páginas**: as setas da tela trocam de página.  Todos os sons de uma página são carregados quando ela abre, e nesse momento
  há silêncio: 2 a 8 segundos, ou 20 a 30 quando havia outra coisa aberta no lugar do Setlist.  Troque de página entre uma
  música e outra.
- **Teclas e encoders**: as setas do teclado andam quadro a quadro, e **SEL** escolhe.  Passando do último quadro, a página vira.
- Se uma página não carregar, a tela diz por quê, em vermelho, até você tocar num quadro para tentar de novo.
- **Bancos**: toque no nome do banco ou da página para ver a lista.

**Ao abrir o Setlist, ele fecha as chains que estavam abertas** e põe as dele.  O que estava aberto fica guardado, fora dos
seus snapshots: *banco > Fechar o Setlist* traz de volta.  Os seus snapshots não são tocados.  Abrir um snapshot fecha o
Setlist.  Os efeitos que um snapshot tiver na chain *Main* continuam ligados quando você volta ao Setlist.

### Editar

Toque em **Editar**.  A tela mostra *EDITANDO*, e nada fica gravado até **Salvar**; **Cancelar** desfaz tudo.

- **Num quadro com som**: trocar o som, nome, volume, oitava, transposição, juntar outro som (*camada*), dividir o teclado
  (*split*, com o ponto de divisão pelos botões ou pela última tecla tocada), mover ou trocar de lugar, tirar.
- **Num quadro vazio**: escolha o motor, o banco e o timbre.
- **Bancos e páginas** (embaixo, à esquerda): criar, renomear, apagar, mudar a ordem.  Apagar sempre pede confirmação.

O que você muda já se ouve no teclado, menos de um segundo depois (há um corte curto nessa hora: é só no modo Editar).

### Limites

- **2 placas SRX por página**, porque o XV-3080 só tem dois lugares.  Na terceira, o Setlist avisa e não deixa escolher.
- **16 timbres do XV-3080 por página** e até 15 sons de outros motores.
- **Os efeitos do XV-3080 são um só conjunto** (MFX, chorus e reverb).  Eles acompanham o quadro escolhido, e mudam quando a
  última nota do XV-3080 é solta.  Se você segura um som do XV-3080 e já toca outro dele, esse outro sai com os efeitos do
  primeiro até você soltar tudo.  Numa camada ou split com dois timbres do XV-3080, valem os do primeiro.

### Onde fica

Os setlists estão em `/zynthian/zynthian-my-data/setlists/setlists.json`.  A cada Salvar, a versão anterior vai para a pasta
`backup`, ao lado.  O Setlist não altera nenhum arquivo do Zynthian, e deve continuar depois de uma atualização; se sumir, rode
o `install.sh` de novo.  Se um Zynthian futuro mudar demais, ele fica de fora e o resto abre normalmente.

## Instalar e atualizar

Com o projeto em `/root/roland-xv` e as ROMs em `/zynthian/zynthian-my-data/files/roland-xv/xv3080/`, num terminal do
Zynthian:

```
/root/roland-xv/zynthian/install.sh
```

Leva uns 8 minutos quando há novidade e reinicia a interface no fim.  Sem novidade, não muda nada.  Antes de trocar
qualquer coisa, guarda a versão anterior em `/root/backup-roland-xv`.

**Atualização do Zynthian** (*Admin > Update Software*): testada em 2026-12-15 no Oram e em 2026-12-18 no Vangelis, não
mexe no XV-3080.  Na tela, o item só aparece quando há versão nova; no webconf, *Software Update* roda sempre.  Se depois dela
ele não aparecer ou não abrir, rode o `install.sh` de novo.

Depois de gravar patches USER, para os nomes novos entrarem na lista do Zynthian:

```
/root/roland-xv/zynthian/install.sh --presets
```

Para desinstalar, deixando as ROMs e a memória da XV:

```
/root/roland-xv/zynthian/install.sh --remove
```

## SoundFonts e Virtual JV

Onde ficam os seus arquivos no Vangelis (as mesmas pastas do Oram):

| o quê | pasta no Zynthian |
|---|---|
| SoundFonts (126 arquivos `.sf2`, 12 GB) | `/zynthian/zynthian-my-data/soundfonts/sf2/` |
| ROMs do Virtual JV e as 19 placas SR-JV80 | `/root/.config/JV880/` |
| gravações | `/zynthian/zynthian-my-data/capture/` |
| sons do Sharp Stage Pianos (só os sons; o programa não está instalado) | `/zynthian/zynthian-my-data/sharp-pianos/` |

A cópia de segurança fica no PC, em `Documents\Zynthian_Backup\Oram-dados-2026-12-19`, com as mesmas pastas dentro e as
somas de cada arquivo em `SHA256SUMS-oram.txt`.  Nada disso vai para o GitHub.

**Repor uma SoundFont**: copie o `.sf2` para a pasta da tabela.  Ela aparece na lista do FluidSynth ao abrir o instrumento.

**Repor o Virtual JV** num cartão novo.  O programa já vem com o Zynthian, desligado e sem ROMs:

1. Copie a pasta `JV880` para `/root/.config/`, sem mudar o nome de nenhum arquivo.
2. Faça a lista de timbres, pelo `ssh`.  Deve falar em 23 bancos, de *JV880 Factory Internal* a *XP-19 House*:

   ```
   regenerate_lv2_presets.sh https://github.com/giulioz/jv880_juce.git
   ```

3. No webconf, *Software > Engines*, marque **VirtualJV**.  Ele aparece em *Add Chain > Instrument > Synth*.

Se depois de uma atualização do Zynthian os bancos sumirem, repita só o passo 2.

**Ao vivo**: XV-3080, Virtual JV e FluidSynth cabem juntos, com folga.  Depois de abrir um snapshot com os três, espere
**um minuto e meio** antes de tocar: no começo pode haver um ou outro estalo.

## Se algo não funcionar

| o que acontece | o que fazer |
|---|---|
| o instrumento abre e fica mudo | espere uns 5 segundos; veja o volume e o canal MIDI; confira se as ROMs estão na pasta |
| o toque num controle não faz nada | a página está em cinza: toque em **SEL/YES** |
| o painel não aparece no navegador | toque de novo em **Painel VNC**, com a página em vermelho; veja no webconf se **Enable VNC** está ligado |
| o Zynthian para de ligar instrumentos novos, ou a tela fica preta ao reiniciar a interface | desligue e ligue o aparelho; já aconteceu depois da queda de um teclado Bluetooth |
| um timbre de placa SRX fica mudo | espere a troca de placa (uns 5 s); veja na página **Expansões** se a placa está num slot |
| o XV-3080 sumiu da lista | no webconf, *Software > Engines*, veja se ele está ligado; se não estiver lá, rode o `install.sh` de novo |
| uma nota fica presa no Setlist | aperte e solte a mesma tecla, ou troque de página e volte: isso solta tudo.  Se o cabo do teclado sair, a nota para sozinha em 1 a 2 segundos; se isso se repetir, troque o cabo |
| tudo toca duas oitavas acima ou abaixo | é o *Global Transpose* do Zynthian (*Admin*, parte *MIDI*), não o XV-3080; deixe em 0 |

## Zynthian Vangelis

Funciona como no Oram, com estas diferenças:

- **Vindo do Oram**: copie à mão só os dados (ROMs, `roland-xv/`, snapshots, SoundFonts) e **não restaure a configuração
  do Oram**: ela quebra a imagem nova.  Depois, rode a atualização pelo menu.  Os snapshots do Oram ficaram no banco
  **001-Oram**.
- **As suas SoundFonts e o Virtual JV** foram copiados do cartão do Oram em 2026-12-19.  Onde ficam e como repor:
  *SoundFonts e Virtual JV*, abaixo.
- **Oito snapshots do Oram abriam com algum som faltando.**  Os originais continuam como estavam, e cada um tem uma cópia
  corrigida no mesmo banco, **001-Oram**.  Use as cópias:

  | original | cópia corrigida | o que mudou |
  |---|---|---|
  | 008 | 021-Drone 008 corrigido | ZynChorus, que não existe no Vangelis, trocado pelo *Calf Multi Chorus* |
  | 009 | 022-Zynesthesia 009 corrigido | piano elétrico StereoRhodes trocado pelo *jRhodes3d* |
  | 014 | 023-Useless 014 corrigido | bateria Salamander, que não está instalada, trocada pela *gmkit* |
  | 016 | 024-Missa 016 corrigido | piano: *Zynthian Salamander Grand* |
  | 017 | 025-Efeitos 017 corrigido | `MS50-Ensemble.sf2`, que já não existia no Oram, trocada pela *SoltonMS50 Ensemble* |
  | 018 | 026-Missa 018 corrigido | piano: *Zynthian Salamander Grand*, também nos ZS3 |
  | 019 | 027-Cenas 019 corrigido | piano: *Zynthian Salamander Grand*, também no ZS3 que o usa |
  | 020 | 028-XV-3080 020 corrigido | a placa SRX-10, que é a do timbre, no slot E; *Global Transpose* em 0 |

- **O piano Zynthian Salamander Grand só toca no Sfizz.**  No LinuxSampler ele derruba o motor, e os snapshots abertos
  depois falham até reiniciar a interface (*Admin > Restart UI*).
- **Não abra o 020 original**: ele põe o *Global Transpose* em +24, duas oitavas acima em tudo.
- **Trocar de snapshot** deixa o XV-3080 mudo por uns 6 s (no Oram, 5).  Ao vivo, prefira ZS3 ainda mais.
- **Estalos curtos nos primeiros minutos depois de abrir um snapshot**: era o Linux arrumando a memória.  Resolvido em
  2026-12-20 por um ajuste no aparelho, o arquivo `/etc/sysctl.d/90-roland-xv.conf` (veja [zynthian.md](zynthian.md), "Os
  atrasos do teste c)").  Se os estalos voltarem depois de uma atualização ou num cartão novo, confira se esse arquivo existe.
- **Não abra o menu *Admin* enquanto toca algo pesado**: ao abrir, o Zynthian procura atualizações na internet por uns 2
  segundos e pode estalar.  Ele também faz isso sozinho uma vez por hora.
- **MIDI Learn**: depois de aprender, gire o botão **de ponta a ponta** uma vez.  O Zynthian precisa disso para saber que tipo
  de botão é; num giro pequeno perto do começo, o controle não se mexe.  *Global learn...* vale sempre; *Chain learn...* só
  com a chain do XV-3080 escolhida.
- **Painel VNC e Panic**: um toque abre o painel, o seguinte fecha.  Precisa da versão do plugin de 2026-12-18 ou mais nova;
  antes dela, no Vangelis, o toque não fazia nada.
- A senha do root é a padrão do Zynthian, `opensynth`, até você trocar.
