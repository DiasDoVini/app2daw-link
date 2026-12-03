# Changelog

Formato baseado em [Keep a Changelog](https://keepachangelog.com/pt-BR/1.1.0/). O projeto segue [versionamento semântico](https://semver.org/lang/pt-BR/): MAJOR quando quebra projetos salvos ou parâmetros, MINOR para funções novas, PATCH para correções.

**Rotina de atualização:** a cada atualização grande do Windows (feature update) ou do JUCE, rode `a2d_probe`, `a2d_engine_test` e `a2d_safety_test` e teste no Ableton antes de publicar. A captura por processo e o mixer do Windows mudam de comportamento entre builds. Ao trocar de versão do JUCE, atualize `A2D_JUCE_VERSION` no `CMakeLists.txt` e o `THIRD_PARTY_NOTICES.md`.

## [Não lançado]

### Adicionado
- Captura do áudio de um app do Windows por processo (application loopback, sem driver virtual), ou de todo o sistema menos o host.
- Plugin VST3 e app Standalone (JUCE 8.0.9) com EQ de 5 bandas, compressor, ambiência, largura estéreo, boost e limiter.
- "Silenciar original": abaixa o app no mixer do Windows e compensa na captura, com restauração ao desligar, ao remover o plugin, por arquivo de recuperação e por um processo vigia quando a DAW é encerrada à força.
- Lista de fontes com os apps tocando e os programas abertos (navegadores aparecem mesmo parados).
- Ferramentas de teste: `a2d_probe`, `a2d_engine_test`, `a2d_safety_test`, `a2d_ui_snapshot`.
- Build baixa o JUCE fixo (FetchContent) quando `external/JUCE` não existe.
