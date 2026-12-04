<p align="center"><img src="docs/images/banner.svg" alt="YouTube Arena" width="100%"></p>

# YouTube Arena

Plugin FFGL (fonte de vídeo) para o **Resolume Arena / Avenue 7** que reproduz vídeos do YouTube — e diretos, e
quase tudo o que o yt-dlp ou o mpv conseguem abrir — diretamente numa clip. Funciona em **Windows (64-bit)** e
**macOS (Apple Silicon e Intel, 10.15+)**.

Por baixo usa:

- **libmpv** para descodificar e desenhar o vídeo diretamente na textura OpenGL do Resolume (com descodificação por
  hardware opcional);
- **yt-dlp** para transformar o link do YouTube nos URLs reais dos streams (vídeo e áudio separados, até 4K);
- **Deno**, o runtime de JavaScript de que o yt-dlp precisa hoje para o YouTube.

## Como fica

O plugin desenha o vídeo diretamente na clip, com a resolução da composição. Quando há algo a dizer, mostra uma
barra em baixo, no próprio output:

<p align="center"><img src="docs/images/playing.png" alt="Vídeo a tocar no output do plugin" width="640"></p>

| Estado | Barra no output |
|---|---|
| Sem link | <img src="docs/images/status-hint.png" alt="Cola um link do YouTube" width="560"> |
| A carregar | <img src="docs/images/status-loading.png" alt="A obter o vídeo do YouTube" width="560"> |
| Erro (ex.: verificação anti-bot) | <img src="docs/images/status-error.png" alt="Erro com instruções e caminho do log" width="560"> |

<sub>Capturas reais do output do plugin, geradas pelo host FFGL de teste do repositório (`tests/test_host.cpp`) com um
vídeo de teste; o padrão de xadrez é a zona transparente.</sub>

## Instalação

### Windows

1. Descarregar `YouTubeArena-Windows.zip` da página [Releases](../../releases) (ou o artefacto mais recente em
   [Actions](../../actions)).
2. Extrair **tudo** para a pasta de plugins do Resolume, por exemplo `Documentos\Resolume Arena\Extra Effects\`.
   Fica assim:

   ```
   Extra Effects\
     YouTubeArena.dll
     YouTubeArena\
       YouTubeArena-mpv.dll   (libmpv)
       yt-dlp.exe
       deno.exe
   ```

   A pasta `YouTubeArena\` tem de ficar ao lado da `.dll`.
3. Reiniciar o Resolume. O plugin aparece em **Sources → YouTube Arena**.

### macOS

1. Descarregar `YouTubeArena-macOS.zip` e copiar `YouTubeArena.bundle` para
   `~/Documents/Resolume Arena/Extra Effects/`.
2. Tirar a quarentena (o plugin não é assinado pela Apple), no Terminal:

   ```sh
   xattr -dr com.apple.quarantine ~/Documents/Resolume\ Arena/Extra\ Effects/YouTubeArena.bundle
   ```
3. Reiniciar o Resolume.

Em **Macs Apple Silicon (M1…M5) com macOS 15 ou mais recente** o bundle já traz tudo: libmpv, yt-dlp e Deno. Em **Macs Intel** o bundle traz o
yt-dlp, mas o libmpv e o Deno têm de vir do Homebrew (`brew install mpv deno`) ou, para o libmpv, do
[IINA](https://iina.io) instalado em `/Applications`.

## Utilização

Arrastar **YouTube Arena** para uma clip e colar o link no parâmetro **URL**. Aceita:

- `https://www.youtube.com/watch?v=…`, `https://youtu.be/…`, Shorts e diretos;
- só o ID do vídeo (`dQw4w9WgXcQ`);
- outros sites suportados pelo yt-dlp (Vimeo, Twitch, …);
- links diretos (`.mp4`, `.m3u8`, `rtmp://`, `srt://`, …) e ficheiros locais.

| Parâmetro | Função |
|---|---|
| URL | Link a reproduzir. Mudar o texto (e carregar em Enter) carrega o novo vídeo. |
| Paste URL | Lê o link da área de transferência: copia o link no browser e carrega neste botão. |
| Reload | Volta a resolver o link (os URLs do YouTube expiram ao fim de algumas horas). |
| Play | Play / pausa. |
| Loop | Repetir no fim. Desligado fica parado no último frame. |
| Restart | Volta ao início. |
| Seek | Salta para a posição (0–100%). |
| Speed | Velocidade 0.1× – 4×. |
| Volume / Mute | Áudio do vídeo (sai pela placa de som predefinida do sistema, não pelo mixer do Resolume). |
| Quality | Altura máxima: 360p … 4K, ou Best. |
| Fit | Fit (barras), Fill (corta) ou Stretch. |
| Flip Vertical | Inverte a imagem. |
| HW Decode | Off, Auto (copy) — predefinido e mais compatível — ou Auto (zero-copy). |
| Update yt-dlp | Atualiza o yt-dlp incluído (Windows). Usar quando o YouTube deixar de funcionar. |
| Compatible Render | Renderizador mpv simplificado: mais leve e resolve imagem preta em alguns drivers. |
| Cookies | Browser cuja sessão do YouTube o yt-dlp usa (Chrome, Firefox, Safari, Edge, Brave). Só é preciso se aparecer o erro da verificação anti-bot. |

## Problemas

Quando alguma coisa corre mal, o plugin escreve a mensagem **no próprio output**, numa barra em baixo, com o caminho
do log. Durante o carregamento mostra "A obter o vídeo do YouTube…" e "A abrir o vídeo…".

O log fica em:

- Windows: `%TEMP%\YouTubeArena.log` (escrever isto na barra de endereço do Explorador)
- macOS: `~/Library/Logs/YouTubeArena.log` — a pasta `Library` está oculta no Finder. Abrir com
  `open ~/Library/Logs/YouTubeArena.log` no Terminal, ou no Finder: menu **Ir → Ir para a pasta…** e colar
  `~/Library/Logs`.

- **Imagem transparente, nada acontece** → ver o log. Normalmente o libmpv ou o yt-dlp não foram encontrados.
- **Imagem preta com som** → ligar **Compatible Render** ou pôr **HW Decode** em Off.
- **"O YouTube pediu a verificação anti-bot"** → em **Cookies**, escolher um browser onde tenhas sessão iniciada no
  YouTube e carregar em **Reload**. No Mac, o Chrome pede autorização no Porta-chaves; o Safari exige dar ao
  Resolume "Acesso total ao disco" em Definições do Sistema → Privacidade e segurança.
- **O YouTube deixou de funcionar** → carregar em **Update yt-dlp** (Windows) ou `brew upgrade yt-dlp deno`
  (no Mac, substituir também `Contents/Resources/yt-dlp` pela versão nova ou apagá-lo para usar o do Homebrew).

Variáveis de ambiente para diagnóstico: `YTARENA_LIBMPV`, `YTARENA_YTDLP`, `YTARENA_DENO` (caminhos alternativos),
`YTARENA_MPV_LOG=v` (log detalhado do mpv) e `YTARENA_MPV_OPTIONS="opcao=valor;opcao2=valor"` (opções extra do mpv).

## Compilar

Requer CMake 3.20+. O SDK FFGL é descarregado automaticamente.

```sh
# Windows (Visual Studio 2022 ou mais recente)
cmake -S . -B build -A x64
cmake --build build --config Release

# macOS (binário universal)
cmake -S . -B build -G Xcode
cmake --build build --config Release
```

O GitHub Actions (`.github/workflows/build.yml`) compila as duas plataformas a cada push e junta o libmpv, o yt-dlp
e o Deno nos pacotes. Criar uma tag `v1.0.0` publica uma Release com os dois zips.

## Arquitetura

<p align="center"><img src="docs/images/architecture.svg" alt="Diagrama: Resolume, plugin, yt-dlp + Deno, YouTube e libmpv" width="100%"></p>

- `src/YouTubeArena.cpp` — plugin FFGL: parâmetros, FBO próprio, cópia para o framebuffer do Resolume.
- `src/Player.cpp` — uma instância mpv por clip. Os comandos ao mpv correm numa thread própria (o thread de render do
  Resolume só chama `mpv_render_*`, como exige a API do mpv), e o yt-dlp corre noutra, sem bloquear o Resolume.
- `src/MpvApi.cpp` — carrega o libmpv em runtime (`LoadLibrary` / `dlopen`), por isso o plugin abre mesmo sem libmpv
  e explica no log o que falta. No Windows a DLL tem um nome único para não colidir com o libmpv de outro plugin.
- `src/Platform.cpp` — caminhos, log, processos filhos (com kill da árvore: yt-dlp + deno) e `getProcAddress` OpenGL.

Licenças de terceiros: ver [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
