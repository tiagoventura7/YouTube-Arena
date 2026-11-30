# Third-party components

YouTube Arena uses or ships the following components:

| Component | Use | License |
|---|---|---|
| [FFGL SDK](https://github.com/resolume/ffgl) (Resolume) | Plugin framework, compiled into the plugin | BSD-style (see FFGL repository) |
| [mpv / libmpv](https://mpv.io) | Video decoding and rendering, loaded at runtime | GPLv2+ / LGPLv2.1+ depending on the build |
| mpv client API headers (`third_party/mpv/include`) | Compile-time headers | ISC |
| [yt-dlp](https://github.com/yt-dlp/yt-dlp) | Resolves YouTube links to stream URLs, run as a separate process | Unlicense |
| [Deno](https://deno.com) (Windows package only) | JavaScript runtime used by yt-dlp for YouTube | MIT |
| Windows libmpv build by [shinchiro](https://github.com/shinchiro/mpv-winbuild-cmake) | Prebuilt libmpv for Windows, renamed to `YouTubeArena-mpv.dll` | see that project |

libmpv, yt-dlp and Deno are unmodified upstream binaries, loaded or started at
runtime. Their source code is available at the links above.
