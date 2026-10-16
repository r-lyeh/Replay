# Licenses

Every licence in this repository: Replay's own, then each third-party part,
where it lives and what it asks. A new dependency or asset gets its line here
when it comes in. (A summary, not legal advice: the licence files themselves
are what count.)

## Replay

| What | Where | Licence |
|---|---|---|
| Replay's own code, docs and tools | everything not listed below | your choice of [μLicense](https://github.com/r-lyeh/uLicense), [Unlicense](https://unlicense.org/), [0-BSD](https://opensource.org/licenses/0BSD) or [MIT-0](https://github.com/aws/mit-0) ([LICENSE.μ](../LICENSE.μ)). None asks for attribution |
| The demo games' pictures (asteroids, lcd, hop's level), the docs' screenshots and the markdown viewer's emoji | `games/*/assets/`, `docs/images/`, `plugins/markdown/emoji/` | Replay's, as above (drawn by scripts made for Replay) |
| The tilemap editor's tileset | `plugins/tilemap/tiles.png`, `tiles.lua` (also `games/hop/assets/tiles.png`) | CC0 1.0 ([LICENSE-tiles.txt](../plugins/tilemap/LICENSE-tiles.txt)): drawn by `plugins/tilemap/tools/make_tiles.py` |
| Deepisle's sprites | `games/common/deepisle.png` | CC0 1.0, ours: drawn by `games/common/tools/make_deepisle.py` (pixel art as text) |
| The 3D samples (ship, crate, arm, blob, house) | `games/common/ship.glb`, `crate.glb`, `crate.png`, `arm.glb`, `blob.glb`, `house.vox` | CC0 1.0, ours: made by `games/common/tools/make_models3d.py` |

## Third-party

| What | Where | Licence | It asks |
|---|---|---|---|
| Lite, the text editor (rxi), and its Replay fork (r-lyeh) | `lite/` | MIT, © 2020 rxi ([lite.license](../editor/3rd/lite/data/lite.license), `lite.h`'s header) | keep the notice |
| Lite's themes (Lite XL team, lite-xl-colors) | `themes/` | MIT, © 2020-present Lite XL team ([LICENSE](../editor/3rd/lite/data/themes/LICENSE)) | keep the notice |
| Lite's plugins from the Lite / Lite XL plugin collections | `plugins/` (the ones that aren't Replay's) | MIT, as their collections (not checked one by one: see [ISSUES.md](ISSUES.md)) | keep the notice |
| Roboto, Roboto Mono (Google; Lite's UI and code fonts; the games' built-in fonts too) | `font.ttf`, `font_bold.ttf`, `monospace.ttf`; `runtime/fonts/sans.ttf`, `sans-bold.ttf`, `mono.ttf` (copies) | Apache 2.0 (named in the fonts) | keep the notice; say if changed |
| Lite's icon font (made with Fontello) | `icons.ttf` | not confirmed: Fontello fonts take their icons' licences (often SIL OFL 1.1 or MIT): see [ISSUES.md](ISSUES.md) | ? |
| stb_image, stb_image_write, stb_truetype (Sean Barrett) | `stb_*.h` | your choice of public domain (Unlicense) or MIT (each file's end) | nothing (public domain) |
| koi_image, koi_image_write (Marceli Antosik: QOI) | `editor/3rd/koi_image*.h` | public domain (Unlicense: each file's end) | nothing |
| cgltf 1.14 (Johannes Kuhlmann: glTF 2.0) | `editor/3rd/cgltf.h` | MIT (the file's end) | keep the notice |
| ufbx 0.23.1 (Samuli Raivio: FBX) | `editor/3rd/ufbx.c`, `ufbx.h` | your choice of MIT or public domain (Unlicense) (`ufbx.c`'s header) | nothing (public domain) |
| tiny_webp (justus2510), from WebP's reference code (Google) | `editor/3rd/tiny_webp.h` | BSD-3-Clause, © 2010-2011 Google Inc., © 2025 justus2510 (the file's header) | keep the notice (source and binaries: in the docs you ship) |
| PUG (r-lyeh) | `editor/images.h` (its reader and writer: our own) | public domain | nothing |
| Lua (PUC-Rio) as minilua (Eduardo Bart) | `editor/3rd/minilua.h` | MIT, © 1994–2026 Lua.org, PUC-Rio (the file's end); © 2020-2026 Eduardo Bart | keep the notice |
| dr_wav, dr_flac, dr_mp3 (David Reid; dr_mp3 based on minimp3 by lieff) | `editor/3rd/dr_*.h` | your choice of public domain (Unlicense) or MIT-0 (each file's end) | nothing |
| stb_vorbis (Sean Barrett) | `editor/3rd/stb_vorbis.c` | your choice of public domain (Unlicense) or MIT (the file's end) | nothing (public domain) |
| jo_mpeg (Jon Olick; C by Wladislav Artsimovich, 1.04) | `editor/3rd/jo_mpeg.h` (the REC button's videos without ffmpeg: MPEG-1) | public domain (its first line) | nothing. MPEG-1 has no active patents |
| C² 1.0.0 (r-lyeh: the C / C² compiler, its runtime) | `editor/3rd/c2/` | your choice of μLicense, Unlicense, 0-BSD or MIT-0 ([LICENSE.μ](../editor/3rd/c2/LICENSE.μ)) | nothing |
| MIR (Vladimir Makarov: C²'s code generator) | `editor/3rd/c2/3rd/mir*` | MIT, © 2018-2024 Vladimir Makarov ([LICENSE](../editor/3rd/c2/3rd/LICENSE)) | keep the notice |
| minicoro (Eduardo Bart: C²'s coroutines) | `editor/3rd/c2/3rd/minicoro.h` | your choice of public domain (Unlicense) or MIT-0 (the file's end) | nothing |
| stb_sprintf 1.10 (Jeff Roberts, Sean Barrett: C²'s printf; two local changes, C²'s) | `editor/3rd/c2/3rd/stb_sprintf.h` | your choice of public domain (Unlicense) or MIT (the file's end) | nothing (public domain) |
| ffmpeg (not shipped: yours, if you put it beside the exe or on the PATH) | run as a separate program by the REC button | LGPL / GPL, depending on the build | nothing for us (it isn't linked or shipped); if you ship it with a game, its licence's terms |
| Spectral's camera shutter (r-lyeh, Spectral's `src/res/audio/camera.wav`) | `editor/sounds/camera.wav` (the REC button's screenshot) | Spectral's: your choice of public domain (Unlicense), 0-BSD or others | nothing |
| SDL 3 (Sam Lantinga and contributors) | `SDL3/`, `SDL3.dll` | zlib ([LICENSE.txt](../editor/3rd/SDL3/LICENSE.txt)) | don't misrepresent the origin; mark altered sources |
| SDL_ttf 3 (Sam Lantinga and contributors) | `SDL3_ttf/`, `SDL3_ttf.dll` | zlib | don't misrepresent the origin; mark altered sources |
| FreeType (inside `SDL3_ttf.dll`; Linux / macOS: the system's) | `SDL3_ttf.dll` | the FreeType License (BSD-style, with credit) or GPLv2, your choice; we take the FTL | credit it in the docs of what you ship: "Portions of this software are copyright © The FreeType Project (www.freetype.org)" |
| HarfBuzz, PlutoSVG (inside `SDL3_ttf.dll`, when the build has them) | `SDL3_ttf.dll` | MIT | keep the notice |
| Hurdy's compiler (apicici) | `runtime/hurdyl/` | MIT, © 2024 apicici ([LICENSE](../runtime/hurdyl/LICENSE)) | keep the notice |
| Teal's compiler, tl.lua 0.24.8 (Hisham Muhammad and contributors) | `runtime/tl.lua` | MIT, © 2019 Hisham Muhammad ([LICENSE-teal.txt](../runtime/LICENSE-teal.txt)) | keep the notice |
| lua-MessagePack (François Perrad) | `runtime/msgpack/` | MIT/X11, © 2012-2023 François Perrad ([COPYRIGHT](../runtime/msgpack/COPYRIGHT)) | keep the notice |
| TweetNaCl's Ed25519 (Bernstein, van Gastel, Janssen, Lange, Schwabe, Smetsers), ported to Lua | `runtime/ed25519.lua` (with SHA-512, written for Replay) | public domain | nothing |
| sfxr (Tomas Pettersson, "DrPetter"), ported to Lua | `runtime/sfxr.lua` (and `plugins/sfxr/`, which uses it) | MIT, © 2007 Tomas Pettersson ("anything goes", with the MIT licence attached: [sfxr's LICENSE.txt](https://github.com/grimfang4/sfxr/blob/master/sfxr/LICENSE.txt); a copy is in `runtime/sfxr.lua`) | keep the notice |


### Third-party assets

| What | Where | Licence | It asks |
|---|---|---|---|
| "kgirls01" (nanofactory: a 3D character, FBX, its texture and clip lists) | `games/common/kgirl/` (kgirls3d's model, the FBX tests') | **CC BY-NC-ND 4.0** ([kgirls01.license](../games/common/kgirl/kgirls01.license); [source](https://sketchfab.com/3d-models/kgirls01-d2f946f58a8040ae993cda70c97b302c)) | credit the author; **not in commercial games**; **not changed** (kept as it came: no conversion, no edits; the importer reads it as is). For a game you sell, replace it |

## What a build ships

A game exported, or the editor shipped, carries Replay's code (no conditions),
Lite (MIT), its themes, plugins and fonts (MIT, Apache 2.0), minilua (MIT;
LuaJIT, MIT too, if you ship that instead), SDL 3 (zlib), stb (public domain) and, when a game uses them, Hurdy,
Teal, MessagePack and sfxr (MIT). The MIT and Apache notices go with it: a
`LICENSES` folder next to the exe with the files above is enough.
