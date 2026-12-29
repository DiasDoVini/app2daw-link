[English](README.md) | **Português (Brasil)**

# App2DAW Link

Captura o áudio de **qualquer aplicativo do Windows** (navegador, player, jogo, Spotify…) e coloca numa pista da sua DAW, ou processa direto no modo standalone, com EQ, compressor, ambiência, largura estéreo e boost/limiter em tempo real.

![UI](docs/ui.png)

- **Sem driver virtual.** Usa a API de *application loopback* do Windows 10 (2004+) e do Windows 11, que captura um processo e os processos filhos dele (por exemplo, todas as abas do Chrome).
- **VST3** (testado para Ableton Live 12) e **Standalone** (sai em qualquer placa de som via WASAPI/DirectSound, e via ASIO se você compilar com o SDK).

## Como funciona

```
App (chrome.exe) ──render──► Windows audio engine ──► alto-falantes (abaixado a −100 dB)
                                   │
                    process loopback (por PID)
                                   ▼
                    ring buffer lock-free ──► resampler adaptativo (drift ±0.2%)
                                   ▼
             ×compensação ► ganho ► EQ 5 bandas ► compressor ► ambiência ► largura ► boost/limiter
                                   ▼
                     pista do Ableton  /  placa de som (standalone)
```

**Silenciar original.** O loopback do Windows é capturado *depois* do volume do app no mixer, então mutar o app também muta a captura. O plugin abaixa o app para −100 dB no mixer (inaudível) e multiplica a captura por 100000. Como tudo é float de 32 bits, o sinal volta idêntico (testado: 0.07439 → 0.07439). O volume original é restaurado:
- quando você desliga a opção ou troca de fonte;
- quando o plugin é removido ou a DAW fecha;
- se a DAW travar ou for encerrada à força: um processo vigia pequeno (`rundll32` com o próprio plugin, ou o próprio `.exe` no standalone) espera o host terminar e restaura os volumes listados no arquivo de recuperação (`%APPDATA%\App2DAW Link\ducked\`). Isso importa porque o Windows guarda o volume de cada app: sem a restauração, o app continuaria mudo mesmo depois de reaberto;
- se até o vigia for encerrado, na próxima vez que o plugin abrir.

Há também uma **proteção de pico**: antes de tocar, o plugin varre o buffer e descarta qualquer áudio que passaria de +12 dBFS depois da compensação. Isso cobre, por exemplo, um app que abre uma nova sessão de áudio antes de ser abaixado. Por último vem um limiter com teto de −0.3 dBFS, ligado por padrão.

**Drift de clock.** O app toca no clock do Windows e a DAW roda no clock da placa. Um resampler Hermite com controle proporcional mantém o buffer no alvo (knob *Buffer*, padrão 40 ms), sem cliques e sem mudança perceptível de afinação.

## Compilar

Requisitos: Visual Studio 2022 (Build Tools com C++), Windows SDK 10.0.20348 ou mais novo, CMake ≥ 3.22 e git. O CMake usa o JUCE de `external/JUCE` se a pasta existir. Se não existir, ele baixa o JUCE 8.0.9 sozinho na configuração (FetchContent). Para manter uma cópia local, rode antes `git clone --depth 1 --branch 8.0.9 https://github.com/juce-framework/JUCE.git external/JUCE`.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
```

O que sai da build:
- `build\App2DAWLink_artefacts\Release\VST3\App2DAW Link.vst3`
- `build\App2DAWLink_artefacts\Release\Standalone\App2DAW Link.exe`

**ASIO (opcional, só no standalone):** baixe o ASIO SDK da Steinberg e configure com `-DA2D_ASIO_SDK_DIR=C:\caminho\asiosdk`.

### Instalar o VST3 (PowerShell como administrador)

```powershell
Copy-Item -Recurse -Force "build\App2DAWLink_artefacts\Release\VST3\App2DAW Link.vst3" "C:\Program Files\Common Files\VST3\"
```

Depois, no Ableton: *Preferências → Plug-ins → Use VST3 System Folder* ligado → *Rescan*.

## Usar no Ableton

1. Crie uma **pista de áudio** e coloque o *App2DAW Link* nela.
2. Em **Fonte**, escolha o app (os que estão tocando aparecem com ●). Também dá para escolher *Todo o sistema*, que captura tudo menos o próprio Ableton, então não há realimentação.
3. Deixe **Silenciar original** ligado para ouvir só a versão processada.
4. Para gravar, roteie a saída dessa pista para outra pista de áudio (*Audio From → [pista do plugin] → Post FX*) e grave nela.
5. **Mixar entrada da pista** soma o que já chega na pista, como um microfone ou guitarra, com o áudio do app. É útil para tocar junto com backing tracks.

A fonte fica salva no projeto pelo nome do executável. Se o app for fechado e aberto de novo, o plugin reconecta sozinho.

## Idioma

A interface vem em **inglês** por padrão. Escolha **Português (Brasil)** na caixa de idioma no canto superior direito da janela do plugin; a escolha é salva junto com o estado do plugin/projeto e vale para todas as instâncias no mesmo processo do host.

## Usar standalone

Abra `App2DAW Link.exe` e, em *Options → Audio/MIDI Settings*, escolha a placa de som de saída. Selecione o app em **Fonte**. A entrada de áudio do standalone vem desligada da mixagem por padrão (*Mixar entrada da pista*).

## Ferramentas de teste

| Alvo | O que faz |
|---|---|
| `a2d_probe` | Testa a captura por processo sem JUCE, incluindo mute e volume no mixer |
| `a2d_engine_test <arquivo.wav>` | Roda o processador real em tempo real contra um processo tocando o WAV. Verifica captura, silenciar/restaurar e ausência de picos |
| `a2d_safety_test` | Segurança do volume: duas instâncias, liga/desliga rápido, troca de fonte, app reiniciado, host encerrado à força (vigia), vigia do plugin via `rundll32` e recuperação sem vigia |
| `a2d_ui_snapshot <saida.png>` | Renderiza a interface em PNG |

Testes manuais que faltam automatizar: trocar o dispositivo de saída padrão com *Silenciar original* ligado, e suspender/retomar o PC.

## Licença

A licença do projeto ainda não foi definida. Como o JUCE é usado sob AGPLv3 e o VST3 SDK sob GPLv3, a distribuição precisa de uma licença compatível com GPLv3 e do código-fonte aberto (a recomendação é AGPLv3). Os componentes de terceiros estão em [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Limitações conhecidas

- Só Windows 10 2004+ e Windows 11 (a API não existe em versões antigas).
- Jogos com anti-cheat que protegem o processo podem bloquear a captura. Nesse caso, use *Todo o sistema*.
- Enquanto *Silenciar original* está ligado, o mixer do Windows mostra o app em 0. Isso é esperado.
- A latência total é o buffer (padrão 40 ms) mais o buffer da DAW ou placa. Para tocar junto, use 15–25 ms se o sistema aguentar.
