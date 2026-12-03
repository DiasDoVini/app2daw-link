# App2DAW Link: roadmap de lançamento

<!-- pm:kanban-note -->
> **Acompanhamento:** o andamento de cada item deste roadmap fica no kanban local (`pm status`; veja a seção "Gestão do projeto" no CLAUDE.md). Este arquivo é a estratégia; o quadro é o estado.

Auditoria de 2026-12-03, feita só por leitura (sem build, sem testes executados, sem alteração de código).

## Estado atual

**Status:** protótipo funcional, com um dia de vida. **Pronto para lançar:** cerca de 35%.

- **O que é:** captura o áudio de um aplicativo do Windows (ou de todo o sistema, menos o host), sem driver virtual, e entrega na pista da DAW ou na placa de som, com EQ de 5 bandas, compressor, ambiência, largura estéreo, boost e limiter.
- **Formatos:** VST3 e Standalone (JUCE 8.0.9, C++17, CMake), só Windows. Cerca de 3,2 mil linhas em `src/` e `tools/`.
- **Testes:** `tools/test/engine_test.cpp` (ponta a ponta com tom de 440 Hz: captura, silenciar e restaurar, picos), `tools/probe` e `tools/test/ui_snapshot.cpp`. A sessão de desenvolvimento registrou o teste ponta a ponta passando; ele não foi reexecutado nesta auditoria.
- **Validação de uso:** o autor confirmou que o Brave aparece na lista ao tocar áudio. Não há confirmação registrada de qualidade no Ableton (silenciar original, estalos, latência).
- **Instalação local:** o VST3 em `C:\Program Files\Common Files\VST3` (02/12, 20:49) é **anterior** à última build (21:09), que mostra também os programas abertos sem áudio.
- **Sessão ativa:** "VST para processamento de áudio em tempo real". Fazer git, licença e mudança de nome em coordenação com ela.

### Riscos

1. **Não há git nem cópia remota.** Todo o código existe só nesta pasta, e há precedente de disco corrompido (D:, out/2026). Risco alto de perda.
2. **Segurança auditiva:** "Silenciar original" baixa o app para −100 dB no mixer e compensa com ganho de 100000×. Há proteção de pico e limiter, mas falha de sincronia, queda da DAW e troca de dispositivo precisam ser testadas à exaustão antes de entregar a terceiros.
3. **Nome:** "Link" pode confundir com **Ableton Link** (tecnologia e marca da Ableton), justamente no público-alvo.
4. **Versão mínima do Windows:** o README diz Windows 10 2004+, mas a documentação da Microsoft para a captura por processo cita um build mais novo (a conferir). Validar em Windows 10 22H2 real.
5. **Anti-cheat e conteúdo protegido** podem impedir a captura, e capturar streaming pode esbarrar em termos de uso. A divulgação não deve prometer "gravar Spotify".

### Sobreposição com o Sonidus

| | App2DAW Link | Sonidus |
|---|---|---|
| Função | Captura em tempo real do áudio de um app | Processamento offline com IA e montagem de VS |
| Formatos | VST3 + Standalone, JUCE 8.0.9 | VST3 + Standalone, JUCE 8.0.9 |
| DSP | Cadeia fixa (EQ 5 bandas, compressor, ambiência, largura, boost/limiter) | FX por pista com conjunto parecido |

**Conclusão:** funções diferentes e complementares. A repetição está nos efeitos e na infraestrutura. **Recomendação:** manter separado. O App2DAW é pequeno e pode ser lançado **antes**, servindo de ensaio para instalador, CI, assinatura e divulgação que o Sonidus vai reutilizar.

## Histórico

| Data | Marco |
|---|---|
| 2026-12-02 | Início: JUCE 8.0.9 em `external/` e sonda de captura por processo (`a2d_probe`) |
| 2026-12-02 | Motor de captura (ring buffer lock-free, resampler adaptativo), cadeia de efeitos, plugin e interface |
| 2026-12-02 | Teste ponta a ponta, snapshot da UI e README; primeira build VST3 + Standalone |
| 2026-12-02 | Lista de fontes passa a incluir programas abertos sem áudio (caso do Brave parado) |
| 2026-12-02 | Autor confirma o diagnóstico: o Brave aparece ao tocar áudio |

## Para lançar (checklist priorizado)

### P0: proteger e validar
- [ ] `git init`, commit inicial e repositório **privado** `DiasDoVini/app2daw-link` com push. O `.gitignore` já exclui `build/` e `external/`. (S)
- [ ] Reinstalar o VST3 atual (fechar o Ableton e copiar como administrador). (S)
- [ ] Validar no Ableton Live 12 com navegador real: silenciar original, falhas de buffer, latência, salvar e reabrir o set, fechar e reabrir o app capturado. (S)
- [ ] Roteiro de segurança do volume: matar a DAW no Gerenciador de Tarefas, remover o plugin, duas instâncias na mesma fonte, trocar o dispositivo padrão, suspender o PC. O volume sempre volta e nunca há estouro. (M)

### P1: preparar para publicar
- [ ] Decidir o nome (evitar "Link"; checar marcas e plugins existentes) **antes** do primeiro release, porque nome e códigos do plugin ficam gravados nos projetos. (S)
- [ ] Adicionar `LICENSE` (recomendado AGPLv3) e avisos de terceiros. (S)
- [ ] Interface e nomes de parâmetros em inglês, mantendo os IDs. (S)
- [ ] README em inglês + `README.pt-BR.md`; trocar caminhos pessoais (`C:\Users\...`) por genéricos; avisar sobre o volume no mixer. (S)
- [ ] CMake baixando o JUCE (`FetchContent`) quando `external/JUCE` não existir; preencher `COMPANY_WEBSITE`. (S)
- [ ] CI no GitHub Actions (Windows): build e `.zip` do release. O teste ponta a ponta precisa de dispositivo de áudio, então fica como teste local obrigatório. (M)
- [ ] Rodar `pluginval` e testar em outra DAW (Reaper, por exemplo). (S)
- [ ] Testar em Windows 10 22H2 e em 44,1/48/96 kHz com buffers pequenos e grandes. (M)

### P2: lançamento
- [ ] Instalador Inno Setup (VST3 + Standalone; a desinstalação restaura volumes). (S)
- [ ] Assinatura de código (para open source, avaliar SignPath Foundation, elegibilidade a verificar). O beta pode sair sem assinatura, com aviso. (M)
- [ ] Vídeo de 60 a 90 s e GIF: navegador → pista do Ableton com efeitos. (S)
- [ ] Página no GitHub Pages. (S)
- [ ] Beta pequeno antes do anúncio. (S)

### Licença: avaliação

Conferir os textos oficiais antes de decidir; isto não é parecer jurídico.

- **JUCE 8:** AGPLv3 ou licença comercial (há nível gratuito com teto de receita).
- **VST3 SDK dentro do JUCE 8.0.9:** GPLv3 ou licença proprietária da Steinberg. A partir do VST 3.8 (out/2025) o SDK é MIT.
- **ASIO (opcional, standalone):** só distribuir build com ASIO depois de conferir os termos da versão do SDK usada. O release inicial pode sair sem ASIO.
- **Recomendação:** open source em **AGPLv3**.

### Formatos e plataformas

| Item | Decisão |
|---|---|
| VST3 + Standalone, Windows x64 | 1.0 |
| CLAP | Opcional, pós-1.0 |
| AU / macOS | Fora do escopo: a captura usa API exclusiva do Windows; no macOS seria outra implementação |
| Max for Live | Não se aplica |

## Canais de lançamento

| Prioridade | Canal | Para quê |
|---|---|---|
| 1 | GitHub Releases | Download, changelog, issues |
| 1 | GitHub Pages | Vídeo, requisitos, download |
| 2 | KVR Audio (base de produtos + fórum) | Público de plugins gratuitos |
| 2 | r/ableton | Teste e divulgação (conferir regras) |
| 3 | r/WeAreTheMusicMakers | Produtores que fazem sampling ou tocam junto com backing track |
| 3 | Gearspace | Feedback técnico |
| 3 | Product Hunt | Ângulo "sem driver virtual" |
| 4 | itch.io | Espelho opcional |
| — | Plugin Boutique | Só se virar produto comercial |

## Idiomas

- **Inglês:** padrão do plugin, README e site.
- **Português (Brasil):** README e, se valer o esforço, interface.
- **Espanhol:** opcional depois (a interface é pequena).

## Refatoração para inglês

**Tamanho: S.**

| Área | Situação |
|---|---|
| Identificadores e comentários | Já em inglês |
| UI (`PluginEditor.cpp`) | Em português sem acentos: rótulos, tooltips, lista de fontes, linha de status (cerca de 50 strings) |
| Nomes de parâmetros (`PluginProcessor.cpp`) | Em português e visíveis na automação da DAW. Os IDs já são em inglês, então renomear é seguro |
| Status (`CaptureController.cpp`) | Poucas mensagens em português; as de `ProcessLoopbackCapture.cpp` já estão em inglês |
| README | Em português (~80 linhas); refazer `docs/ui.png` depois da tradução |

## Manutenção pós-lançamento

- Testar a cada grande atualização do Windows (a captura e o mixer podem mudar de comportamento).
- Template de issue com versão do Windows, DAW, taxa de amostragem, buffer e a linha de status (`buffer / drift / falhas`).
- Lista pública de apps testados e de apps que bloqueiam a captura.
- Atualizar o JUCE e rodar `pluginval` antes de cada release.
- `CHANGELOG.md` e versionamento semântico; qualquer falha na restauração de volume é correção urgente.
