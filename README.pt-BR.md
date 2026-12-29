<h1 align="center">Great-One</h1>

<p align="center">
  <b>Bloodborne no Android</b>, com a dublagem brasileira, login online mais firme e melhorias de velocidade e calor.<br>
  Jogado e testado no Galaxy S25 Ultra.
</p>

<p align="center"><a href="README.md">English</a> · <b>Português (Brasil)</b></p>

<p align="center">
  <a href="https://github.com/Thiago86/Great-One/releases/latest"><img src="https://img.shields.io/github/v/release/Thiago86/Great-One?label=baixar&color=8b1e1e" alt="Baixar a última versão"></a>
  <img src="https://img.shields.io/badge/testado-Galaxy%20S25%20Ultra-d6a64a" alt="Testado no Galaxy S25 Ultra">
  <img src="https://img.shields.io/badge/Android-9%2B-3ddc84?logo=android&logoColor=white" alt="Android 9 ou mais novo">
  <img src="https://img.shields.io/badge/GPU-Adreno%206xx%20%7C%207xx%20%7C%208xx-lightgrey" alt="Adreno 6xx, 7xx e 8xx">
  <a href="LICENSE"><img src="https://img.shields.io/badge/licen%C3%A7a-GPL--3.0--or--later-blue" alt="GPL-3.0-or-later"></a>
</p>

O Bloodborne (PS4, **v1.09**) roda aqui como código ARM64 nativo: é um port, não um emulador. É experimental. Você precisa ter a sua própria cópia do jogo; nenhum arquivo dele está neste repositório.

Esta é a nossa versão, modificada desde dezembro de 2026 a partir de outro projeto ([créditos](#créditos-e-licença)).

## O que nós mudamos

### Idiomas

- **Português (Brasil) agora toca a dublagem brasileira**, e não só os textos. A sua cópia do jogo precisa ter os arquivos de voz (`sound/*_ptb.fsb`). Os sons sem arquivo brasileiro continuam como eram.

### Jogo online

- **The Hunter's Dream:** o login pelo Discord não falha mais quando o celular corta a rede do app enquanto você está no navegador. O app tenta de novo até o código expirar e salva a conta mesmo que você tenha fechado a janela.
- **Usuário e senha** são salvos enquanto você digita, então continuam lá quando você volta do navegador.

### Velocidade e calor

- **Nitidez sem cópias.** Com o GSR 2, o quadro inteiro era gravado quatro vezes na memória até receber a nitidez e ficar pronto. Agora é uma vez só. Em 24 quadros comparados no computador, com a nitidez em 0,60, nenhuma cor mudou mais que 1 nível em 255.
- **Etapas vazias fora.** O jogo pede uns 12 desenhos sem destino por quadro, e cada um custava ao chip gráfico uma etapa que não desenhava nada. Elas somem, e os comandos do quadro vão em poucos blocos em vez de 20.
- **Geração de quadros mais leve.** A busca de movimento usa o tamanho em que o jogo desenha a cena, e não um maior: a escala padrão passou de 0,75 para 0,60.
- **Tela em 60 Hz sem a geração de quadros.** Antes ela ficava em 120 Hz sem necessidade.
- **Quem amplia a imagem é a tela, não o chip gráfico.** Na resolução 720p, o quadro pronto tem 1560×720 no S25 Ultra. Antes, o chip gráfico ampliava cada um para 3120×1440, inclusive na geração de quadros. Agora essas etapas lidam com um quarto dos pixels.
- **As texturas ficam carregadas.** Com pouca memória livre, o jogo ficava jogando texturas fora e carregando de novo: 7.899 vezes em uma sessão de cinco minutos. Agora só sai o que está parado há algum tempo.
- **Limite de 24 FPS**, para jogar sem cooler: um quinto a menos de quadros para calcular do que em 30. Com a geração de quadros em 2×, a tela recebe 48 por segundo.
- **Marcadores de travamento desligados.** O chip gráfico fazia de 1.450 a 2.580 anotações por quadro, só para investigar travamentos.
- **Menos memória parada.** Em celulares com até 12 GB, até 320 MB de memória de carga sem uso voltam para o sistema.
- **Turnip Gen8 V37 nos Adreno 8xx.** O V41 travou o chip gráfico várias vezes no S25 Ultra; o V37 não travou no mesmo trecho.
- **Um aviso quando o celular está quente demais.** O Android pode segurar o chip gráfico em 160 MHz, dos 1200 que ele tem, principalmente na tomada, e aí nenhuma versão roda bem. Agora o jogo avisa na tela, com a temperatura e o que fazer.
- **Registro de consumo.** A cada 30 segundos o log do jogo recebe o consumo da bateria, a temperatura, a memória livre e o uso do processador. Desde a versão 15 ele também diz no que mais o celular está gastando energia: outros apps, rede, brilho da tela, acessórios USB, gravação de tela.
- **Teto para o relógio do processador: o S25 Ultra recusa.** Para os mesmos 29 FPS, ele gastou 7,1 W com o processador acima de 2 GHz e 6,0 W entre 1,6 e 2 GHz, então valeria a pena segurar o relógio. Mas o sistema da Samsung recusou todos os caminhos que tentamos nas versões 13 e 14.

O limite de FPS é seu: nada baixa ele sozinho.

## Testado no Galaxy S25 Ultra

Snapdragon 8 Elite (Adreno 830), 12 GB de RAM, Android 17.

| | Resultado |
|---|---|
| Dublagem brasileira | Funciona |
| Login no The Hunter's Dream | Funciona |
| Login no Seamless Hunt | Não confirmado |
| Driver Turnip V37 | Nenhum travamento do chip gráfico desde a troca |
| Velocidade, com limite de 30 FPS e geração de quadros em 2× | Versão 12: de 28 a 30 FPS nos primeiros 5 minutos e acima de 27 até os 7; com o celular quente, caiu para menos de 20 |
| O mesmo no carregador, começando com 38 °C | Versão 13: 30 FPS por uns 3 minutos, depois de 21 a 27 (43 a 53 na tela) |
| Fora do carregador, começando com 37,5 °C | Versão 14: uns 57 na tela por 3 minutos e meio, depois de 26 a 42. O celular gastou de 7 a 10 W, uns 3 W a mais do que o jogo explica. Na versão 15 eles sumiram; não sabemos o que eram |
| Fora do carregador, começando quente, com 41,7 °C | Versão 15: de 53 a 59 na tela por 8 minutos, com pequenas quedas o tempo todo. O celular gastou de 4 a 6 W e ficou abaixo de 43 °C |
| Celular quente, sem a geração de quadros | Versão 13: 25 FPS. Ela não faz o jogo ficar mais rápido: só esconde a queda |
| Calor sem cooler | De 5 a 8 W até a versão 12, de 4 a 6 W na versão 15. O celular ainda baixa o relógio do chip gráfico depois de alguns minutos; continuamos trabalhando nisso |
| Volta para a lâmpada | O jogo fechou uma vez; causa não encontrada |
| Texturas com pouca memória | Corrigido na versão 12: nenhuma recarga por falta de memória em 8 minutos |
| Versão 16 | Pior que a 15: lenta e com rastros na imagem. O ritmo novo fazia até três quadros gerados seguidos com o chip gráfico já atrasado, e uma opção com nome confuso fez ele voltar a ampliar a imagem. As duas coisas saíram na 17 |
| Versão 17 | Não abria: o APK levava um programa que precisava de uma função que o APK não tinha. Corrigido na 18, e a montagem agora confere isso |
| Versão 18 | Pior que a 15: de 52 a 55 na tela, e defeitos na imagem. Ela levava o trabalho de memória da nossa versão do Dark Souls 3 no Bonfire e as etapas de desenho inteiras. Nenhum dos dois ajudou: aqui o chip gráfico precisa de uns 35 ms por quadro, e em 30 FPS só cabem 33 |
| Versão 19 | De novo o motor da 15, e igual a ela: de 55 a 58 na tela, com quedas. O chip gráfico ficou 95% ocupado a 443 MHz |
| Versão 20 | 30 quadros reais, nenhum gerado. Só foi jogada na tomada, com a bateria a 43 °C: o Android segurou o chip gráfico entre 160 e 389 MHz, dos 1200 que ele tem, e deu de 16 a 29 FPS. A 443 MHz o quadro do jogo sozinho leva de 28,5 a 30 ms, então ali deve segurar os 30; ainda não foi jogada assim |
| Versão 21 | A mais estável até agora: de 58 a 60 na tela por 10 minutos, com geração de quadros em 2× e GSR 2 em Performance, fora da tomada e começando a 32 °C. A bateria chegou a 42 °C. O trabalho do chip gráfico por quadro ficou igual ao da versão 19, então o mérito é principalmente do celular frio, com o chip gráfico entre 443 e 837 MHz |
| Versão 21, sem geração de quadros | **Segurou os 30 FPS:** de 29,8 a 30,0 por 8 minutos, fora da tomada e começando quente, a 42 °C. A única queda, para 29,2, foi enquanto uma área carregava. O chip gráfico ficou ocupado de 61 a 68% do tempo. A bateria ainda esquentou, até 44 °C, perto do ponto em que o Android corta a velocidade do chip |

### Os ajustes que usamos

Uma instalação nova já começa com eles:

- **Graphics settings:** resolução 720p, GSR 2 em Balanced, limite de 30 FPS, VSync desligado, Model detail em Game default, Texture quality em Auto, efeitos desligados.
- **Bloodframe:** desligado, para 30 fixos. Com ele ligado (LSFG 3.1 em 2×, flow scale 0.60, performance mode e FP16, com o seu próprio `Lossless.dll`) a tela recebe até 60, e só segura isso com o celular frio: depois que o calor baixa o relógio do chip gráfico, o quadro do jogo e o gerado juntos levam mais que os 33 ms disponíveis.

### Para jogar sem cooler

- **Deixe o jogo fora do Gaming Hub da Samsung.** Neste celular o jogo ficou mais lento e esquentou muito mais com ele.
- **Jogue fora do carregador e comece com o celular frio.** Carregar esquenta a bateria junto com o jogo. Na mesma noite, com os mesmos ajustes: de 58 a 60 na tela fora da tomada, começando a 32 °C, e de 28 a 46 na tomada, a 43 °C.
- **Feche vídeos flutuantes.** Eles ocupam memória e gastam energia enquanto você joga.
- **Teste o limite de 24 FPS** com a geração de quadros em 2× quando o contador ficar pulando entre 50 e 60: a tela recebe 48 fixos, e o chip gráfico, que não segura 30 depois que o celular baixa o relógio dele, trabalha com folga.

## Como colocar o jogo para rodar

1. **Baixe o app** em [Releases](https://github.com/Thiago86/Great-One/releases/latest) ou [compile o seu](#compilar). O APK do projeto original não tem as nossas mudanças.
2. **Coloque o jogo no celular.** Em Menu → **Game folder**, escolha a pasta com o jogo 1.09 extraído (`eboot.bin`, `sce_module/`, `sce_sys/` e o resto) ou use **Install from PKG** (o jogo base e a atualização 1.09). Use o `eboot.bin` original: os já modificados para 60 FPS travam. Testado com o **CUSA03173**.
3. **Gere o código nativo**, uma única vez. O app avisa com **Native code needed**; toque em **Build on this phone** ([detalhes](#código-nativo)).
4. **Escolha o idioma** em Menu → **Game settings** → **Language** → Português, Brasil.

O menu abre deslizando o dedo da borda esquerda ou com o botão Voltar.

## Código nativo

O código do jogo é traduzido para ARM64 uma vez, no seu celular, a partir dos seus próprios arquivos. O resultado pertence aos donos do jogo: não existe para baixar em lugar nenhum, nada é enviado para a internet e **você nunca deve compartilhá-lo**.

| | |
|---|---|
| Tempo | 7 min 43 s no S25 Ultra |
| Calor | O processador trabalha no máximo o tempo todo: tire a capa e não deixe o celular no colo |
| Carregador | Deixe conectado |
| Memória | O ideal é ter uns 4 GB livres; com menos de 1,5 GB não começa |
| Espaço | Cerca de 1 GB enquanto trabalha e 130 MB no fim |

Se a geração parar no meio, o app oferece **Continue the build** na próxima vez. Ele pede uma nova geração quando uma atualização muda essa parte ou quando você troca os arquivos do jogo. Os seus saves ficam.

## O que o app tem

- **Upscaling:** Snapdragon GSR 2 (padrão) ou FSR 3.1.
- **Geração de quadros:** Bloodframe, de 2× a 4×.
- **Qualquer formato de tela**, de 4:3 a 32:9, com saída de 360p até a resolução da sua tela.
- **Velocidade real do jogo** mesmo quando o FPS cai até 20, sem câmera lenta.
- **Controles:** na tela, controles físicos, troca de botões e vibração.
- **Jogo online:** cooperação, PvP, notas e manchas de sangue pelo The Hunter's Dream ou pelo Seamless Hunt. Trapaças e pausa ficam desligadas no online.
- **Hunter's Atlas:** mapa ao vivo em uma segunda tela ou como minimapa, com rotas.
- **Mods** (.zip, .7z, .pkg), **trapaças**, pausa e cópia de segurança dos saves.

## Ajustes

- **Render resolution** define o tamanho da cena em relação à saída: Quality 67%, Balanced 59%, Performance 50%, Ultra Performance 33%. Quanto menor, mais leve e mais borrado.
- **Model detail:** o padrão do jogo é o mais fiel. "Lowest" desenha modelos distantes mais simples e alivia o chip gráfico; até a versão 22 ele deforma o cenário, o que o código da 2.5.2 corrige.
- **Acima de 1080p** o jogo usa muito mais memória: evite com 12 GB de RAM ou menos.

### Geração de quadros

- **Lossless Scaling (LSFG 3.1)**, o padrão, usa o seu próprio `Lossless.dll`.
- **MAKO-FG** (experimental) não precisa de arquivo nenhum.

Se for usar: 2×, performance mode e FP16 ligados. **8-bit images** corta pela metade as cópias da geração de quadros; é novo e começa desligado.

### Drivers do chip gráfico

No **Automatic**, o app escolhe o driver que vem dentro dele:

| Chip gráfico | Driver |
|---|---|
| Adreno 8xx | Turnip Gen8 V37, de StevenMXZ |
| Adreno 6xx / 7xx | Turnip Gen8 V41 Patched, de StevenMXZ |
| Mali | Só para testes; o jogo ainda não roda |

O driver de fábrica do celular ainda não roda o jogo (tela preta). Outros drivers podem ser baixados ou instalados pelo menu.

## Problemas

Menu → **Report a problem** salva um zip com os logs, sem saves e sem arquivos do jogo. Os problemas desta versão são nossos: não os envie ao projeto original.

## Compilar

Você também precisa do APK 2.5.1 do [projeto original](#créditos-e-licença), de onde vêm os arquivos do app que não mudaram:

```bash
git clone --recursive https://github.com/Thiago86/Great-One.git
cd Great-One
bash tools/android/build_bionic_deps.sh      # uma vez: NDK e bibliotecas nativas
bash tools/android/build_bionic.sh           # o processo do jogo e as ferramentas
bash tools/android/build_nosso_apk.sh Bloodborne-2.5.1.apk 22 out/Great-One.apk
```

O app é instalado ao lado do original, com ajustes e saves próprios.

## Problemas e ideias

Abra uma [issue](https://github.com/Thiago86/Great-One/issues), em português ou inglês. Para um problema, anexe o zip que Menu → **Report a problem** salva. Use a versão 22 ou mais nova para isso: as anteriores deixam o seu endereço IP e o nome da conta online nos logs.

## Versões

| Versão | Data | O que mudou |
|---|---|---|
| **22** | 29/12/2026 | Os logs não levam mais o seu endereço IP nem o nome da sua conta online; o aviso de calor só aparece quando o chip gráfico fica abaixo de 30% da velocidade. O jogo roda como na versão 21 |
| **21** | 28/12/2026 | O driver do chip gráfico desenha direto na memória em vez de em blocos; a imagem é a mesma. Um aviso na tela quando o celular está tão quente que o Android cortou a velocidade do chip gráfico |
| **20** | 28/12/2026 | 30 quadros reais sem geração de quadros, do jeito que a nossa versão do Dark Souls 3 fica estável; a geração continua a um toque, em Menu → Bloodframe |
| **19** | 28/12/2026 | Volta ao motor da 15; as opções que deixaram a 16 lenta saíram do menu, e as opções de teste aparecem em português no celular em português |
| **18** | 28/12/2026 | A versão 17, agora abrindo |
| **17** | 28/12/2026 | O ritmo dos quadros volta a ser o da 15, e o calor não muda mais o limite de FPS; memória em passos pequenos e código do jogo mantido na memória, os dois da nossa versão no Bonfire; opções de teste em português; o log diz o que cada quadro demorado estava fazendo |
| **16** | 28/12/2026 | Mais quadros gerados quando um do jogo atrasa; etapas de desenho inteiras desde o início. Deixou o jogo lento no S25 Ultra: use a 19 |
| **15** | 25/12/2026 | 60 na tela quando o celular esquenta (20 × 3), etapas de desenho inteiras, o log mostra o que mais gasta energia |
| **14** | 25/12/2026 | Nitidez sem cópias, etapas vazias fora, ritmo fixo de 24 FPS quando esquenta, geração de quadros mais leve |
| **13** | 25/12/2026 | Tentativa de teto para o relógio do processador (o S25 Ultra recusou); o log mostra onde o chip gráfico gasta o tempo |
| **12** | 25/12/2026 | Texturas ficam carregadas com pouca memória; limite de 24 FPS; menu sem o botão de doação; mais dados no registro de consumo |
| **11** | 25/12/2026 | A tela amplia a imagem; marcadores de travamento desligados; menos memória parada; registro de consumo |
| **9 e 10** | 22/12/2026 | Turnip Gen8 V37 dentro do app para os Adreno 8xx |
| **1 a 8** | 22/12/2026 | Dublagem brasileira, login no The Hunter's Dream, ajustes iniciais |

As versões até a 22 usam a base 2.5.1 (branches de `versao-12` a `versao-22`). O código do branch principal já está na 2.5.2 e ainda não foi testado no celular; ao instalar, o app pede para gerar o código nativo uma vez.

## Créditos e licença

Based on bbport by deadinside28 — https://github.com/deadinside28/bloodborne_pc

Port para Android de onde esta versão partiu: [Bloodborne-Android](https://github.com/ducvd89/Bloodborne-Android), de ducvd89.

Também usamos [shadPS4](https://github.com/shadps4-emu/shadPS4), [ARM_bloodborne_pc](https://github.com/MaSieS4Fun/ARM_bloodborne_pc), [FEX-Emu](https://github.com/FEX-Emu/FEX), [fexdroid](https://github.com/cobrabm12/fexdroid), [Mesa](https://gitlab.freedesktop.org/mesa/mesa), [mesa-unified](https://github.com/whitebelyash/mesa-unified), os [drivers Turnip de StevenMXZ](https://github.com/StevenMXZ/Adreno-Tools-Drivers), [panvk-kbase-android](https://github.com/JICA98/panvk-kbase-android), [Snapdragon GSR](https://github.com/SnapdragonStudios/snapdragon-gsr) (Qualcomm), [FSR-Vulkan](https://github.com/FireBurn/FSR-Vulkan), [Bloodframe](https://github.com/ducvd89/bloodframe), [lsfg-vk](https://github.com/PancakeTAS/lsfg-vk) de PancakeTAS e o [fork do GameNative](https://github.com/Ragnarok93/lsfg-vk-android), MAKO FG de Eugenio Segala ([CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/), sem uso comercial), [GoldHEN cheats](https://github.com/GoldHEN/GoldHEN_Cheat_Repository), [Hunter's Atlas](https://github.com/MikeTat1988/HuntersAtlas) de MikeTat1988, [BBSC](https://github.com/CLSAMG22/BBSC) e [droogie/bbhost](https://github.com/droogie/bbhost). Os servidores online são do [Seamless Hunt](https://seamlesshunt.com) e do [The Hunter's Dream](https://thehuntersdream.com), que não têm ligação com este app.

Licença [GPL-3.0-or-later](LICENSE), com os [termos adicionais](ADDITIONAL_TERMS.md) do bbport (veja [NOTICE](NOTICE)); avisos de terceiros em [THIRD_PARTY_LICENSES.txt](tools/android/frontend/THIRD_PARTY_LICENSES.txt). Sem ligação com a Sony Interactive Entertainment, a FromSoftware, a Samsung, a Qualcomm, a Valve ou os desenvolvedores do Lossless Scaling.
