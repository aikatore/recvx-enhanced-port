# Third-party notices

This repository contains only the PC port's own code (MIT, see `LICENSE`). It
contains no game data: you need your own copy of Resident Evil Code: Veronica X
(PS2, US, SLUS-20184). Resident Evil and Code: Veronica are trademarks of
Capcom; this project is not affiliated with or endorsed by Capcom, Sony, Sega
or CRI Middleware.

## Git submodules (fetched, not included in this repository)

| Component | Path | Source | License |
|---|---|---|---|
| recvx-decomp (decompilation of the game), `pc-port` branch of a fork | `decomp/` | https://github.com/aikatore/recvx-decomp (upstream https://github.com/AshfordFamily/recvx-decomp) | MIT, Copyright (c) 2024-2026 AshfordFamily; see `decomp/LICENSE` |
| Sega Katana (Dreamcast) SDK headers | `decomp/include/recvx-decomp-katana` | https://github.com/SkeletonPicture/recvx-decomp-katana, a submodule of the decomp | third-party, proprietary (Sega); not redistributed here |
| CRI Middleware (ADX/Sofdec) headers and PS2 libraries | `decomp/include/recvx-decomp-cri` | https://github.com/SkeletonPicture/recvx-decomp-cri, a submodule of the decomp | third-party, proprietary (CRI Middleware); not redistributed here. The PC build uses only the headers, not the `.a` libraries |
| Metrowerks CodeWarrior compiler (`recvx-decomp-mwcc`) | `decomp/include/recvx-decomp-mwcc` | submodule of the decomp | not fetched by default (`update = none`) and not used by the PC build |

## Fetched by CMake at configure time (FetchContent)

| Component | Version | Source | License |
|---|---|---|---|
| SDL 3 (static; skipped with `-DRECVX_VENDORED_SDL=OFF`, which uses the system SDL3) | release-3.4.22 | https://github.com/libsdl-org/SDL | zlib |
| HIDAPI, bundled with SDL 3 (`src/hidapi`: controllers over USB and Bluetooth HID) | SDL's | https://github.com/libusb/hidapi | BSD-3-Clause (one of its three licence options; also GPL-3.0 or its original licence) |
| yuv2rgb, bundled with SDL 3 (`src/video/yuv2rgb`: YUV to RGB conversion) | SDL's | https://github.com/descampsa/yuv2rgb | BSD-3-Clause, Copyright (c) 2016 Adrien Descamps |
| Dear ImGui | v1.93.1 | https://github.com/ocornut/imgui | MIT |
| miniupnpc | miniupnpc_2_3_5 | https://github.com/miniupnp/miniupnp | BSD-3-Clause |
| libnatpmp | 134fc89e | https://github.com/miniupnp/libnatpmp | BSD-3-Clause |
| Monocypher | 4.0.3 | https://github.com/LoupVaillant/Monocypher | BSD-2-Clause or CC0-1.0 (dual) |
| xxHash (header only: XXH3, the hash PCSX2 names texture replacements by) | v0.8.4 | https://github.com/Cyan4973/xxHash | BSD-2-Clause |
| bcdec (header only: BC1-BC7 decoding for HD texture packs) | 80859ed3 | https://github.com/iOrange/bcdec | MIT or Unlicense (dual) |
| zstd (its decompressor only, `lib/common` and `lib/decompress`: Wii disc images in Dolphin's RVZ format for the Umbrella Chronicles import, the zstd codecs of CHD disc images) | v1.6.0 | https://github.com/facebook/zstd | BSD-3-Clause (dual with GPL-2.0; used under BSD), Copyright (c) Meta Platforms, Inc. and affiliates |

Each is pinned to one commit (the version above is its tag) and checked by its SHA-256: `pc/CMakeLists.txt`,
`pc/server/CMakeLists.txt`; updating them: `docs/BUILDING.md` "Dependency versions".

## Linked by the toolchain

| Component | Where | Source | License |
|---|---|---|---|
| mingw-w64 runtime and winpthreads (the Windows builds link with `-static`: both are in `recvx.exe`) | Windows | https://www.mingw-w64.org | winpthreads: MIT and BSD-3-Clause (Lockless Inc.); runtime: public domain, ZPL-2.1 and others, see its text |
| GNU C Library (the co-op server `recvx-server` is linked statically) | the server archive | https://www.gnu.org/software/libc/ | LGPL-2.1-or-later, with parts under other licences (its `LICENSES`). Our source is public, so the server can be rebuilt and relinked: `docs/SERVER.md` "Building" |
| libstdc++ and libgcc (Linux and Windows, static) | the game | https://gcc.gnu.org | GPL-3.0 with the GCC Runtime Library Exception: no notice needed |
| LLVM libc++ (Android, `c++_static`) | the APK | https://libcxx.llvm.org | Apache-2.0 WITH LLVM-exception: no notice needed |

## Licence texts in the downloads

Every release archive has a `licenses/` folder with the licence texts of what its binaries link; the APK carries
them as assets and shows them in F1 > Licences. The build copies them from the fetched sources and from
`pc/licenses/` (`cmake/licenses.cmake`), `pc/tools/package.sh` refuses an archive without them, and the ctest
`licenses` checks that every fetched dependency has its text and is listed here:

| File | Component | In |
|---|---|---|
| `recvx-decomp.txt` | recvx-decomp (`decomp/LICENSE`) | the game |
| `SDL3.txt`, `SDL3-hidapi.txt`, `SDL3-hidapi-bsd.txt`, `SDL3-yuv2rgb.txt` | SDL 3, HIDAPI (its licence choice and the BSD text), yuv2rgb | the game |
| `imgui.txt` | Dear ImGui | the game |
| `miniupnpc.txt`, `libnatpmp.txt` | miniupnpc, libnatpmp | the game |
| `monocypher.txt` | Monocypher | the game, the server |
| `zstd.txt`, `xxhash.txt`, `bcdec.txt` | zstd, xxHash, bcdec | the game |
| `SMAA.txt`, `BioRand.txt`, `Arm-optimized-routines.txt` | the texts below (`pc/licenses/`) | the game |
| `BioRand-common.txt` | BioRand common's key routing (`pc/biorand/routing/LICENSE`) | the game |
| `winpthreads.txt`, `mingw-w64-runtime.txt` | mingw-w64 (`pc/licenses/`, from mingw-w64 v11.0.1, Ubuntu 24.04's) | Windows |
| `glibc-COPYING.LIB.txt`, `glibc-LICENSES.txt` | the GNU C Library (`pc/licenses/`, glibc 2.39, Ubuntu 24.04's) | the server |

## Included in this repository (the Android app, `android/`)

| Component | Path | Source | License |
|---|---|---|---|
| SDL 3's Java sources (its Android activity), copied from SDL's `android-project` at the version above, unchanged but for the lines marked `recvx:`; they must match the native SDL | `android/app/src/main/java/org/libsdl/app/` | https://github.com/libsdl-org/SDL (release-3.4.22) | zlib |
| Gradle wrapper 8.12 (`gradlew`, `gradlew.bat`, `gradle-wrapper.jar`, sha256 2db75c40...8046 as Gradle publishes it) | `android/gradlew*`, `android/gradle/wrapper/` | https://gradle.org | Apache-2.0 |

## Text from other projects

| Component | Path | Source | License |
|---|---|---|---|
| BioRand option labels, help texts, defaults and seed-string format (written anew in C from RandoConfig.cs and MainWindow.xaml; no game data) | `pc/src/host/biorand_opts.c` | https://github.com/biorand/classic (commit c8df994) | MIT, Copyright (c) 2022-2026 Ted John |
| BioRand's CVX item names (`ReCvItemIds.cs`) and original item spots (`data/recv/rdt.json`: room, spot id, item, count), turned into C tables by `pc/tools/biorand_spoiler_data.py` | `pc/src/host/spoiler_data.inc` | https://github.com/biorand/classic (commit 7955765) | MIT, Copyright (c) 2022-2026 Ted John |
| BioRand classic's CVX map (`data/recv/rdt.json`: rooms, doors, item spots, script offsets) and CVX item facts (`RECV/ReCvItemIds.cs`, `RECV/ReCvItemHelper.cs`: names, attributes, stack sizes, ammo, quantities), converted by `pc/tools/biorand_cvx_map.py` into a new schema and corrected and completed against the game (indices, flags and offsets only; no game data) | `pc/biorand/data/cvx_map.json` | https://github.com/biorand/classic (master 1e6f5d7) | MIT, Copyright (c) 2022-2026 Ted John |
| BioRand common's key routing (`Routing/*.cs`: route finder, softlock solver, graph types; `main` 72cbfc2 with branch `fix-softlock-routes` a66445d merged), ported to C++ with its tests and their test data (`re2.json`, `re9_multiconsume.json`: route graphs, no game data); in the generator module `recvx_biorand` | `pc/biorand/routing/` (its licence: `pc/biorand/routing/LICENSE`) | https://github.com/biorand/common | MIT, Copyright (c) 2024 Ted John |
| SMAA shader functions (SMAA.hlsl expanded for GLSL 3.30, the parts SMAA 1x uses) and its area/search texture generators (Scripts/AreaTex.py, Scripts/SearchTex.py, ported to C; the textures are computed at start, not shipped) | `pc/src/gs/aa.c`, `pc/src/gs/smaa_tables.h` | https://github.com/iryoku/smaa | MIT, Copyright (C) 2013 Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro, Diego Gutierrez |
| The algorithms of `sinf`/`cosf`/`sincosf` and `powf` (written anew in C from them, operation for operation) with their polynomial coefficients and tables, as glibc 2.44 ships them (glibc took them from Arm's optimized-routines) | `pc/src/host/pc_math.c` | https://github.com/ARM-software/optimized-routines | MIT (optimized-routines: MIT OR Apache-2.0 WITH LLVM-exception), Copyright (c) 2017-2024 Arm Limited |

FXAA (`pc/src/gs/aa.c`) is our own implementation of the published FXAA 3.11 algorithm (Timothy
Lottes, NVIDIA); it contains no NVIDIA code, so NVIDIA's FXAA header license does not apply.

Their licence texts: `pc/licenses/SMAA.txt`, `BioRand.txt`, `Arm-optimized-routines.txt` (in the downloads:
`licenses/`). SMAA's license:

```
Copyright (C) 2013 Jorge Jimenez (jorge@iryoku.com)
Copyright (C) 2013 Jose I. Echevarria (joseignacioechevarria@gmail.com)
Copyright (C) 2013 Belen Masia (bmasia@unizar.es)
Copyright (C) 2013 Fernando Navarro (fernandn@microsoft.com)
Copyright (C) 2013 Diego Gutierrez (diegog@unizar.es)

Permission is hereby granted, free of charge, to any person obtaining a copy
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
the Software, and to permit persons to whom the Software is furnished to do so,
subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software. As clarification, there is no
requirement that the copyright notice and permission be included in binary
distributions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS
FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```
