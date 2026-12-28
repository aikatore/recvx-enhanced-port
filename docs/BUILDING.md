# Building

The game is built as a **32-bit (i686) executable**: the game's data and the decompiled code
assume the PS2's 32-bit pointers (see [ARCHITECTURE.md](ARCHITECTURE.md#data-model-and-memory)).
CMake refuses a 64-bit configuration unless asked for the experimental 64-bit build (see
[64-bit configuration](#64-bit-configuration)), which converts the disc's 32-bit formats on load.

Only GCC is supported (Linux GCC with multilib, mingw-w64 GCC for Windows). Clang and MSVC lay
out the decomp's data differently (32-byte array alignment, bitfields) and misrender. (The
experimental [Windows on Arm](#windows-on-arm) build is made with clang.)

## Getting the sources

```sh
git clone --recursive https://github.com/aikatore/recvx-enhanced-port.git
cd recvx-enhanced-port
# or, in an existing clone:
git submodule update --init --recursive
```

`decomp/` is the recvx-decomp fork (branch `pc-port`), which pulls the Katana and CRI header
submodules. The decomp's large Metrowerks compiler submodule (`recvx-decomp-mwcc`) is marked
`update = none` and is skipped; the PC build does not need it.

CMake downloads SDL 3, Dear ImGui, miniupnpc, libnatpmp and Monocypher at configure time
(FetchContent), so the first configure needs network access. Versions and licenses:
[THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md).

## Linux

### Dependencies

- CMake 3.20 or newer, Ninja (or Make), Git
- GCC and G++ with 32-bit multilib support (`gcc -m32` must work)
- 32-bit development libraries for the SDL backends you want: X11 and/or Wayland, OpenGL (Mesa),
  PulseAudio/PipeWire/ALSA. SDL is built from source and linked statically, but it loads these
  libraries at run time and only builds the backends whose 32-bit libraries it finds.

Examples (package names vary between releases):

| Distribution | Packages |
|---|---|
| Arch / CachyOS | `gcc` `lib32-gcc-libs` `cmake` `ninja` `lib32-libx11` `lib32-libxext` `lib32-libxcursor` `lib32-libxrandr` `lib32-wayland` `lib32-mesa` `lib32-libpulse` `lib32-alsa-lib` `lib32-pipewire` |
| Debian / Ubuntu | `gcc-multilib` `g++-multilib` `cmake` `ninja-build`, plus the `:i386` variants of the X11/Wayland, Mesa and audio `-dev` packages (after `dpkg --add-architecture i386`) |

### Build

```sh
cmake -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/linux-i686.cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
./build/pc/recvx            # first start asks for the disc image
```

`CMAKE_BUILD_TYPE` defaults to `RelWithDebInfo`. The executable is `build/pc/recvx`, next to it the native BioRand's
generator module `librecvx_biorand.so` (built with the game, also by `--target recvx`; Windows `recvx_biorand.dll`,
Android `librecvx_biorand.so` in the APK) and its standalone tool `recvx-biorand` (`--iso IMAGE --seed N [--config
FILE] --out RUNS_DIR`, [BIORAND_NATIVE.md](BIORAND_NATIVE.md)); the
co-op server and its test client are built alongside it (`build/pc/server/`).

### Running on older distributions (glibc)

With `RECVX_GLIBC_COMPAT=ON` (the default on Linux) the executable needs **glibc 2.34 or newer**,
whatever glibc the build machine has. `cmake/glibc_compat.h` is force-included into every source
file and binds math functions to their old symbol versions; `cmake/glibc_compat.c` provides the
newer C23/BSD symbols (`__isoc23_*`, `strlcpy`, `_dl_find_object`, ...) that SDL, ImGui and
libgcc would otherwise pull in. 2.34 is the floor because that release moved `pthread_*`,
`dlopen` and the `time64` functions into libc. Check the result with:

```sh
objdump -T build/pc/recvx | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1   # GLIBC_2.34
```

`-DRECVX_GLIBC_COMPAT=OFF` binds whatever the build machine's glibc provides.

At run time the 32-bit glibc, a 32-bit OpenGL 3.3 driver and the 32-bit X11/Wayland and audio
libraries must be installed (on Arch: `lib32-glibc`, `lib32-mesa`, `lib32-libx11` or
`lib32-wayland`, `lib32-libpulse` or `lib32-pipewire`). SDL takes the sound backends whose headers it finds at
configure time (`Audio drivers:` in the output); `pc/src/audio/audio.c` tries PipeWire, ALSA, then PulseAudio.

## Windows

### Cross-build from Linux (mingw-w64 GCC)

```sh
cmake -B build-win -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-i686.cmake \
      -DMINGW_PREFIX=/path/to/usr -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build-win --target recvx
```

`MINGW_PREFIX` is the directory that holds `bin/i686-w64-mingw32-gcc`; omit it when the
compiler is on `PATH`. Tested with Arch's `mingw-w64-gcc` (i686, UCRT). The packages do not need to be installed system-wide: unpacking
`mingw-w64-{gcc,binutils,crt,headers,winpthreads}` into a directory is enough.

**What to ship:** `build-win/pc/recvx.exe` alone. SDL3, miniupnpc, libnatpmp, libstdc++, libgcc
and winpthreads are linked statically; only Windows system DLLs remain (UCRT, kernel32, ws2_32,
opengl32 loaded at run time, ...). `i686-w64-mingw32-strip recvx.exe` removes the debug info.
The executable needs Windows 10 or later (or the Universal C Runtime update on 7/8.1) and an
OpenGL 3.3 driver.

The Windows build uses the same memory layout as Linux (image base `0x30000000`, ASLR off for the image: see
[Hardening flags](#hardening-flags);
GCC bitfield layout via `-mno-ms-bitfields`) and keeps frame pointers so the crash log can walk
the stack. With a fixed image base, `i686-w64-mingw32-addr2line -f -e recvx.exe ADDR` resolves
addresses from `recvx.log`.

The Windows build is tested under Wine; reports from real Windows machines are welcome.

### Native Windows build

Not tested. A native MSYS2 MINGW32 GCC toolchain may work with the same CMake files; MSVC and
clang-cl are not supported.

## 64-bit configuration

Experimental (Linux x86-64 and Windows x64). `-DRECVX_64BIT=ON` with a 64-bit compiler builds the
same game as a 64-bit program, with the platform layer, the co-op server and the tests. It
converts the disc's 32-bit formats on load and keeps no fixed address (ARCHITECTURE.md "64-bit:
pointers in the game's data"). It plays as the 32-bit build does: the same pictures, frame stream
and sound in every scenario of `identity_check.sh`, saves and co-op across both (ARCHITECTURE.md
"Determinism", COOP.md "Mixed architectures").

```sh
cmake -B build64 -G Ninja -DRECVX_64BIT=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo     # Linux x86_64
cmake -B build-win64 -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-x86_64.cmake -DRECVX_64BIT=ON \
      -DMINGW_PREFIX=/path/to/usr -DCMAKE_BUILD_TYPE=RelWithDebInfo              # Windows x64 (cross)
ninja -C build64 && ctest --test-dir build64                                     # the game is build64/pc/recvx
ninja -C build-win64                                                             # build-win64/pc/recvx.exe
```

Linux needs the 64-bit versions of the libraries listed under [Dependencies](#dependencies) (no
multilib); the executable is a PIE and needs glibc 2.34 or newer like the 32-bit one
(`objdump -T build64/pc/recvx | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1`). The Windows
executable is relocatable (ASLR, high-entropy addresses) and imports the same system DLLs as the
32-bit one; its crash report names where the image was loaded (`x86_64-w64-mingw32-addr2line` takes
an address minus that plus `0x140000000`). On Linux the backtrace gives offsets into `recvx`.

`pc/glue/layout32.c` pins the byte formats: the disc's 32-bit layouts of Ninja models, motions and
texture lists and of the room file's header (`pc/include/pc_disc32.h`, which a 64-bit build converts
on load), the tables read in place, the save region and the sizes the code takes as literals.
`pc/glue/coop_own.c` pins the 32-bit layout co-op sends an enemy's state in, which a 64-bit build
writes field by field (ARCHITECTURE.md "64-bit: pointers in the game's data").

To count what is left, compile the game's files again with the decomp's `-w` taken out and
`-Wpointer-to-int-cast -Wint-to-pointer-cast` added (from `build64/compile_commands.json`, with
`-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`): each warning is a pointer kept in, or made from, a 32-bit int.

## arm64

Experimental, the [64-bit configuration](#64-bit-configuration) for 64-bit ARM: Linux (built and
run under qemu-user, see below; CI builds and tests it natively, see [the 64-bit jobs](#the-64-bit-jobs))
and Windows on Arm (built only, never run). Natively on an arm64 Linux machine nothing special is
needed (`cmake -B build-arm64 -G Ninja -DRECVX_64BIT=ON`, the 64-bit packages of [Dependencies](#dependencies)). The game itself is the one of the x86 builds;
what the processors do differently is handled where it matters ([ARCHITECTURE.md](ARCHITECTURE.md#determinism-across-architectures):
the float functions, fused multiply-adds, `char`, float conversions). The
build itself:

- no SSE: `-msse2 -mfpmath=sse` are x86 only, the VU code takes its NEON path (ctest `vu`; the
  plain C one with `RECVX_VU_PORTABLE`, ctest `vu_portable`); the float functions come from
  `pc_math.c`, as on every build;
- SDL's NEON sample conversions round differently from its SSE2 and plain C ones: SDL is told not
  to use NEON (`SDL_CPU_FEATURE_MASK`);
- on Linux the read-only data gets a segment of its own (`-z separate-code`, the x86 default), as
  the game writes into it (`memory.c`);
- any page size of 4, 16 or 64 KB (Android's 16 KB, Asahi's 16 KB, some servers' 64 KB): the
  segments are 64 KB aligned (the arm64 default `max-page-size` of GNU ld and lld), `memory.c` rounds
  to the page size the system reports, the scratchpad's candidate places are 64 KB steps and every
  other mapping is the system's choice. qemu-user cannot change its page size; under qemu a
  preloaded shim that reports 16 or 64 KB pages and refuses unaligned `mmap`/`mprotect`/`munmap`
  as such a kernel does gives the 4 KB run's frames and no refused call.

### Cross-build for Linux

`cmake/linux-aarch64.cmake` takes a GCC cross compiler (`aarch64-linux-gnu-gcc` by default,
`-DAARCH64_PREFIX=` for another) and, unless the arm64 libraries are installed as Debian/Ubuntu
`:arm64` packages, a sysroot with the Debian layout (`-DCMAKE_SYSROOT=`). It builds a PIE, as on
x86-64.

```sh
# Debian / Ubuntu: gcc-aarch64-linux-gnu g++-aarch64-linux-gnu, and after dpkg --add-architecture arm64
# the :arm64 variants of the -dev packages under Dependencies (libc6-dev, X11, Wayland, Mesa, ALSA, ...)
cmake -B build-arm64 -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/linux-aarch64.cmake -DRECVX_64BIT=ON
ninja -C build-arm64                                                  # build-arm64/pc/recvx

# elsewhere, e.g. Arm GNU Toolchain (aarch64-none-linux-gnu) and a Debian arm64 sysroot
cmake -B build-arm64 -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/linux-aarch64.cmake -DRECVX_64BIT=ON \
      -DAARCH64_PREFIX=aarch64-none-linux-gnu- -DCMAKE_SYSROOT=/path/to/sysroot
```

A sysroot without root rights: the arm64 `.deb` packages of `libc6-dev`, `libgcc-14-dev`,
`libstdc++-14-dev` and the `-dev` packages of [Dependencies](#dependencies) with their
dependencies, each unpacked (`ar x`, then `data.tar.*`) into one folder, with `lib` a link to
`usr/lib` (the dynamic loader's path); for running the game
also `libegl-mesa0`, `libgl1-mesa-dri`, `libgles2`, `libgbm1`.

GCC or clang (`-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
-DCMAKE_C_COMPILER_TARGET=aarch64-linux-gnu -DCMAKE_CXX_COMPILER_TARGET=aarch64-linux-gnu
-DCMAKE_LINKER_TYPE=LLD`, the Android NDK's compiler): both give the x86 builds' frames and sound.
The game's `lq`/`sq` ignore an address's low four bits, so the buffers they reach are declared
16-byte aligned, as the PS2 and the x86 compilers place them; on arm64 GCC aligns arrays to 8 and
clang to their element's alignment (clang builds before that drew a new game's first room in another
order).

### Testing under qemu

With `qemu-aarch64` (qemu-user, the static build; no binfmt needed) on the `PATH` the toolchain
file makes it ctest's emulator (`qemu-aarch64 -L <sysroot>`), so `ctest --test-dir build-arm64`
runs the arm64 tests. Under qemu 10.0 `net` fails (qemu does not pass `SO_TIMESTAMPNS` on) and
`rdv_fuzz` stops in LeakSanitizer (`ASAN_OPTIONS=detect_leaks=0` runs it); `rdv_paths`,
`rdv_handover` and `rdv_nat` start the server and client by path, so they need binfmt or, in a
folder of their own, wrapper scripts named `recvx-server` and `recvx-client` that keep their path
as the process name (`exec -a "$0" qemu-aarch64 -L <sysroot> <binary> "$@"`: `rdv_handover` finds
the server by it), passed to `pc/server/test_*.sh`.

The game runs headless under qemu with software OpenGL (Mesa's llvmpipe from the sysroot), about
2 frames a second:

```sh
LIBGL_ALWAYS_SOFTWARE=1 SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy \
  qemu-aarch64 -L /path/to/sysroot build-arm64/pc/recvx <disc image> --skip-intro --size 640x480
```

Mesa may try a GPU it finds in `/dev/dri` (through qemu); hiding it helps (`unshare -rm sh -c
'mount -t tmpfs none /dev/dri; exec ...'`). `pc/tools/identity_check.sh` takes a script that runs
the game this way as either binary; the scripted runs count frames, so the speed does not matter.

Measured on x86-64 Linux with Arm GNU Toolchain 15.2, a Debian 13 arm64 sysroot (Mesa 25.0.7) and
qemu 10.0.13: in all seven scenarios of `identity_check.sh` the arm64 build's frame stream and
sound are the i686 build's, frame for frame and sample for sample, on the native path and with
`RECVX_NATIVE3D=0`; co-op between an arm64 and an i686 or x86-64 game sends no pointer. Pictures of
3D scenes differ by a few levels: llvmpipe draws the same stream differently on arm64 and x86-64
(and on x86-64 between Mesa versions), so pictures compare only on one OpenGL implementation.

### Windows on Arm

`cmake/mingw-aarch64.cmake` builds with [llvm-mingw](https://github.com/mstorsjo/llvm-mingw)
(clang and lld: there is no mingw-w64 GCC for arm64 here):

```sh
cmake -B build-winarm64 -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-aarch64.cmake -DRECVX_64BIT=ON \
      -DLLVM_MINGW=/path/to/llvm-mingw -DCMAKE_BUILD_TYPE=RelWithDebInfo
ninja -C build-winarm64                                               # build-winarm64/pc/recvx.exe
```

It has not been run; it is made with clang, whose Linux arm64 build gives the x86 builds' frames and
sound (see above). Its crash report names the image's load address like the x64 build's
(`aarch64-w64-mingw32-addr2line`).

## Android

Experimental: the [arm64](#arm64) game as an Android app (`android/`, for players
[ANDROID.md](ANDROID.md)). It is SDL3's `android-project`: SDL's Java activity (its sources in
`android/app/src/main/java/org/libsdl/app`, at the SDL version of `pc/CMakeLists.txt`, unchanged but for the lines marked `recvx:`: update
both together), our `RecvxActivity`, and Gradle running this repository's CMake for the native part,
`libmain.so` (the `recvx` target as a shared library, SDL3 linked into it, `-DRECVX_64BIT=ON`) and `librecvx_biorand.so`
(the native BioRand's generator, which the game loads only to generate; Gradle's `targets`).
`cmake/sdl_java_check.cmake` stops the Android build (and fails ctest `sdl_java` on the desktop) when the Java's
`SDL_MAJOR/MINOR/MICRO_VERSION` differ from the fetched SDL's (SDLActivity would refuse to start) or a `recvx:` line
is gone. After an SDL update: copy SDL's `android-project/app/src/main/java/org/libsdl/app/` over ours and put the
`recvx:` lines back (`git log -p -- android/app/src/main/java/org/libsdl/app`). The native build also writes the
licence texts of what `libmain.so` links into the APK's assets (`licenses/`, `RECVX_LICENSES_DIR`); F1 > Licences
shows them.

| | |
|---|---|
| App | `de.cvxenhanced.recvx`, "CVX Enhanced Port"; version from `project(recvx_pc VERSION x.y.z)`: versionName `x.y.z`, versionCode `xxyyzz` |
| ABIs | `arm64-v8a` and `x86_64` (emulators, x86 Chromebooks); `-PrecvxAbis=arm64-v8a` for one |
| SDK | compileSdk / targetSdk 35, **minSdk 29** (Android 10: AAudio, the storage access framework's persistable grants; the NDK's own workarounds below API 30 are overridden where they matter, see below) |
| Tools | JDK 17, Android SDK command-line tools, `platforms;android-35`, `build-tools;35.0.1`, `ndk;28.2.13676358` (r28c), `cmake;3.31.6`; Gradle 8.12 (the wrapper, checksummed), Android Gradle plugin 8.7.3 |

```sh
export JAVA_HOME=/path/to/jdk-17 ANDROID_HOME=/path/to/android-sdk
sdkmanager --install "platforms;android-35" "build-tools;35.0.1" "ndk;28.2.13676358" "cmake;3.31.6"
cd android
./gradlew assembleDebug        # app/build/outputs/apk/debug/app-debug.apk, signed with the debug key
# -PrecvxDeps=../build/_deps   CMake's dependencies from a desktop build's _deps (no download; the same versions)
```

`sdkmanager` asks to accept the SDK licenses once (`sdkmanager --licenses`). The first build downloads
Gradle, the Android Gradle plugin and, per ABI, CMake's dependencies (FetchContent) unless
`-PrecvxDeps` names them. The game is compiled `RelWithDebInfo` in both build types; the APK gets the
stripped `libmain.so`, the unstripped one stays in `app/build/intermediates/cxx/` (for
`llvm-addr2line -f -e libmain.so <offset>` on a crash report's lines).

A debug APK takes the desktop's test aids as environment variables from its start intent
(`RecvxActivity`, ignored by a release build), `;`-separated:
`adb shell am start -n de.cvxenhanced.recvx/.RecvxActivity --es recvx_env "'RECVX_PERF_LOG=5;RECVX_TELEPORT=60:0:11:0'"`
(start it from stopped: `adb shell am force-stop de.cvxenhanced.recvx` first).

`-PrecvxHwasan` builds the debug APK with HWAddressSanitizer (Android 14 or newer, nearly full speed): a heap,
stack or global overflow or a use after free ends the game with a report in `adb logcat`. It does not see inside
the game's own arenas (rooms, `Ps2_malloc_mem`). `RECVX_TEST_CRASH=heap:60` proves that it is on.

**Release build.** There is no release keystore in the repository. Make one once and keep it (an
update must be signed with the same key):

```sh
keytool -genkeypair -v -keystore recvx-release.jks -alias recvx -keyalg RSA -keysize 4096 -validity 10000
./gradlew assembleRelease -PrecvxKeystore=/path/to/recvx-release.jks -PrecvxKeyAlias=recvx \
          -PrecvxStorePassword=... -PrecvxKeyPassword=...          # app/build/outputs/apk/release/app-release.apk
```

(Without the properties `assembleRelease` gives an unsigned APK.) `apksigner verify --print-certs` shows
the key, `zipalign -c -P 16 -v 4` the 16 KB alignment of the libraries.

What the native side does differently on Android (all behind `__ANDROID__`, so the desktop builds'
objects are unchanged; `pc/src/host/android.c` is only built there; `RECVX_MOBILE` and `mobile.c` are what it shares with iOS):

- **Compiler.** The NDK's clang: the same compiler as the clang arm64 Linux build that gives the i686
  build's frames and sound (see [arm64](#arm64)). The NDK's default `-Werror=format-security` is a
  warning (our texts' translations are format strings).
- **Linking.** `-z max-page-size=16384` (16 KB pages, Android 15 devices; also r28's default) and
  `--rosegment`: the read-only data the game writes into needs a segment of its own (the NDK links
  with `--no-rosegment` below API 30, which puts it in the code's segment, which can't be made
  writable).
- **The image is a library.** The executable is the system's `app_process`; `memory.c` finds
  `libmain.so` among the loaded objects by an address in it, makes its read-only data and RELRO
  writable and registers its segments as DMA regions.
- **The scratchpad.** ART's boot image usually holds `0x70000000`; the fallback takes the next free
  place in `0x7xxxxxxx` or `0x4..0x6xxxxxxx`, never `0x1..0x2xxxxxxx` (ART's heap, and the 64-bit DMA
  handles live there).
- **Threads.** The game thread is made with 8 MB of stack (bionic's default is 1 MB; Linux and
  Windows give 8 MB); the render thread is SDL's main thread (Java's, 1 MB: its largest frames are a
  few tens of KB).
- **Files.** The current directory is the app's folder on the shared storage
  (`Android/data/de.cvxenhanced.recvx/files`: `save/`, `mods/`, `recvx.log`, `recvx-crash.log`).
  The disc image is a `content://` URI from the system file picker (SDL's file dialog,
  `ACTION_OPEN_DOCUMENT`); `RecvxActivity` takes its persistable read permission, `recvx.ini` keeps
  the URI. `pc_fopen` opens such a URI through `android.c`: one descriptor per URI
  (`ContentResolver.openFileDescriptor`, through SDL), each `FILE*` with its own position
  (`funopen64` over `pread`), so the disc (an ISO or a CHD, `import/chd.c`), the audio streams and the movie
  player read at once as from a path.
- **Log and crashes.** The log is always on (`recvx.log`) and goes to logcat (tag `recvx`); a crash
  writes `recvx-crash.log` with the frame chain as `libmain.so+offset`, then the system's handler
  writes its tombstone.
- **Lifecycle.** In the background SDL stops the render thread and the audio; the game thread waits
  at its next vblank (`kernel.c`). A lost GL context (SDL makes a new one) calls
  `gs_context_reset()` (a weak symbol the renderer defines) on the render thread. Quitting (the title's
  EXIT, the system ending the activity) runs the same ordered stop as the desktop, then only `libmain.so`'s
  exit handlers (`__cxa_finalize` with its `__dso_handle`: `exit()` would also destroy the system libraries'
  objects under Android's graphics threads, an abort in hwui) and returns from `SDL_main`; SDL finishes the
  activity and `RecvxActivity.onDestroy` ends the process.
- **Not on Android:** the update installer (the check names a newer version at the title; an APK is
  installed by the system), the BioRand generator (a desktop .NET program), `RECVX_WATCHDOG`
  (bionic's `backtrace()` is API 33). Audio: AAudio or OpenSL ES (SDL), no driver hint.

**Testing without a device.** The APK is checked with `aapt2 dump badging`, `zipalign -c -P 16`,
`apksigner verify` and `llvm-readelf -l` (every `LOAD` segment 16 KB aligned). The bionic-specific
native paths run under `qemu-aarch64` on an Android emulator image's own bionic (its `linker64`,
`libc.so` and the system libraries `libmain.so` needs, from `system.img` and the runtime and i18n
APEXes): a small host program `dlopen`s the APK's `libmain.so` as the activity does and runs
`ps2_memory_init` (the image found, its read-only data written, the scratchpad placed, also with
`0x70000000` held, DMA handles for the image and an 8 MB thread stack), `pc_fopen` on a `content://`
URI (several `FILE*`s on one descriptor) with `cdvd_open_image` and the `SLUS_201.84` check on the
US and a European disc, and the crash report. The Android emulator itself needs KVM.

## macOS

Experimental: the 64-bit game on Macs with an Apple chip (arm64 only), built on a Mac with Xcode's command line tools, CMake
3.20 or later and Ninja. CMake and Ninja may be unpacked release archives; nothing is installed.

```sh
cmake -B build -G Ninja -DRECVX_64BIT=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo    # a release: -DRECVX_TEST_OVERRIDES=OFF
cmake --build build
pc/tools/package_macos.sh dist build    # dist/recvx-enhanced-port-VER-macos-arm64.dmg and ...-debug.tar.gz
```

- The oldest macOS is 11.0 (`CMAKE_OSX_DEPLOYMENT_TARGET`, the first for these Macs). The app is `de.cvxenhanced.recvx`, signed ad hoc:
  no Apple account, so the player allows it once ([USER_GUIDE.md](USER_GUIDE.md#on-a-mac)).
- `build/pc/recvx game.iso` runs without the app and keeps its files next to itself, as on Linux. From the `.app` they are in
  `~/Library/Application Support/CVX Enhanced Port`, the log always on.
- Constants are linked into the data segment (`pc/CMakeLists.txt`): the game writes into its string literals, and pages of a signed
  image can't be made writable at run time.
- Graphics are Apple's OpenGL 4.1. `SDL_VIDEO_DRIVER=offscreen` gives a window that is never shown (the offscreen driver
  needs EGL), so the check scripts run; `--gles` doesn't work.
- `pc/tools/mac_run.sh` runs the Mac's build over ssh as if it were a local binary: `identity_check.sh BUILD/pc/recvx
  pc/tools/mac_run.sh OUT` compares it with a Linux build. The frame stream and the sound must be identical; pictures
  differ by rounding, as between any two OpenGL drivers.
- ctest skips `launcher_manifest` (GNU tar); a Mac has no network namespaces, so the co-op scripts don't run there.
- `sample PID` and Instruments replace `--profile-samples`; crash addresses: the report's first line has the `atos` command.

## iOS

Experimental: the iPhone and iPad app (arm64), built on a Mac with Xcode (iOS SDK 27.1 or later, else the
open iPhone Duo shows the game in a small window; no Apple account), CMake and Ninja.

```sh
cmake -B build-ios -G Ninja -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DRECVX_64BIT=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo -DRECVX_TEST_OVERRIDES=OFF
cmake --build build-ios --target recvx
pc/tools/package_ios.sh dist build-ios    # dist/recvx-enhanced-port-VER-ios-arm64.ipa and ...-debug.tar.gz
```

- The `.ipa` is signed ad hoc, without entitlements or a profile: the sideload tool signs it with the player's Apple ID
  ([USER_GUIDE.md](USER_GUIDE.md#on-an-iphone-or-ipad)). The oldest iOS is 15.0, the oldest Xcode 27 builds for.
- Simulator: `-DCMAKE_OSX_SYSROOT=iphonesimulator` in a build folder of its own; the script then writes `CVX Enhanced Port.app`
  for `xcrun simctl install`. `SIMCTL_CHILD_RECVX_...=` before `simctl launch` sets a variable of [DEV_TOOLS.md](DEV_TOOLS.md).
  The simulator draws on the processor (a few frames a second), and that renderer loses triangles close to the camera (a corner
  of the floor, a searchlight); the frame stream and the sound are those of Linux (`identity_check.sh` with `mac_run.sh`,
  `INI="aspect=0 touch_controls=0"`).
- `RECVX_MOBILE` is Android and iOS: `mobile.c` (background, ways to hold it), the touch controls, the menus' choices. `RECVX_IOS` alone:
  `ios.m` (the Documents folder, the document picker and its copy of the disc image, haptics, the screen's scale) and the safe
  area sideways (`touch.c`). The BioRand generator is linked in; no child processes, no code made at run time.
- In the background nothing may draw: the render thread waits in `mobile_event`, the game thread at its next vblank.
- iOS moves the app's folder at every install: `recvx.ini`'s paths are moved along (`ios.m mobile_home`).
- Without Apple's multicast entitlement (paid accounts) the app finds no router by UPnP; NAT-PMP and the co-op server work.

## Co-op server only

`recvx-server` (see [SERVER.md](SERVER.md)) has no game, SDL or disc dependencies and can be
built on its own, for example on a server machine:

```sh
cmake -S pc/server -B build-server -DCMAKE_BUILD_TYPE=Release
cmake --build build-server
./build-server/recvx-server --help
```

On Linux it is linked statically by default (`RECVX_SERVER_STATIC=ON`), as a static PIE
([Hardening flags](#hardening-flags)). A container build is
in `pc/server/Dockerfile`, a systemd user unit in `pc/server/recvx-server.service`.

The co-op hub server `recvx-hub` ([HUB.md](HUB.md) section 2) builds the same way from `pc/hub`
(`cmake -S pc/hub -B build-hub -DCMAKE_BUILD_TYPE=Release`; static with `RECVX_HUB_STATIC=ON`, the default), with
`recvx-hub-client` (status, status-json, oper, hello, `load N`), `pc/hub/Dockerfile` and `pc/hub/recvx-hub.service`.

## Release packages

`pc/tools/package.sh OUT_DIR [--linux build] [--windows build-win] [--linux64 build64] [--windows64 build-win64]
[--linuxarm64 build-arm64] [--windowsarm64 build-winarm64] [--server build-server] [--hub build-hub]` packs finished builds into the release archives, named after the version in the
top-level `CMakeLists.txt` (`project(recvx_pc VERSION ...)`):

| Archive | Contents |
|---|---|
| `recvx-enhanced-port-VER-linux-i686.tar.gz` | `recvx` and `librecvx_biorand.so` (the native BioRand's generator, loaded at run time; both stripped), README, LICENSE, THIRD_PARTY_NOTICES, CHANGELOG, `docs/USER_GUIDE.md`, `recomplauncher.json`, `licenses/`, empty `mods/` and `mods/textures/` (each with a short README.txt) |
| `recvx-enhanced-port-VER-windows-x86.zip` | `recvx.exe` and `recvx_biorand.dll` (stripped), the same docs and folders |
| `recvx-enhanced-port-VER-linux-x86_64.tar.gz`, `...-windows-x64.zip` | the experimental [64-bit builds](#64-bit-configuration), as above (`x86_64-w64-mingw32-strip`: `WIN64_STRIP` or `$MINGW_PREFIX/bin`) |
| `recvx-enhanced-port-VER-linux-arm64.tar.gz`, `...-windows-arm64.zip` | the experimental [arm64 builds](#arm64), as above (`aarch64-linux-gnu-strip`: `ARM64_STRIP`, `strip` on an arm64 machine; `aarch64-w64-mingw32-strip`: `WINARM64_STRIP` or `$LLVM_MINGW/bin`) |
| `recvx-server-VER-linux-x86_64.tar.gz` | `recvx-server` (static), `recvx-client`, example config, systemd unit, `docs/SERVER.md`, `licenses/` |
| `recvx-hub-VER-linux-x86_64.tar.gz` | `recvx-hub` (static), `recvx-hub-client`, example config, systemd unit, `docs/HUB.md`, `docs/SERVER.md`, `licenses/` |
| `...-linux-i686-debug.tar.gz`, `...-windows-x86-debug.zip` (and the 64-bit ones) | the unstripped binaries, for `addr2line` on crash-log addresses (Android's `...-android-arm64_experimental-debug.tar.gz`, the unstripped `libmain.so`, comes from the [Android job](#the-android-job)); in CI they stay in each build job's artifacts and are not published on the release page |
| `recvx-enhanced-port-VER-macos-arm64.dmg`, `recvx-enhanced-port-VER-ios-arm64.ipa` | not from `package.sh`: `package_macos.sh` and `package_ios.sh`, on a Mac; added to a release [by jobs of their own](#the-macos-and-ios-jobs) |

It also writes `RELEASE_NOTES.md` (this version's CHANGELOG section, requirements and first start,
a note on the 64-bit and the arm64 builds when their archives are in `OUT_DIR`, the README's AI note) and `SHA256SUMS`. No disc image or game data goes into any archive.
The CHANGELOG section is the one headed `## VER` or `## VER (date)` exactly; when it is missing or empty (the
version bumped while the heading still says `## Unreleased`) `package.sh` stops before making anything, so neither
a tag's build jobs nor its release go out without notes.

`licenses/` in each archive holds the licence texts of what its binaries link statically (`THIRD_PARTY_NOTICES.md`
lists them): the build copies them from the fetched sources and `pc/licenses/` into `BUILD_DIR/licenses/`
(`cmake/licenses.cmake`, the list at the end of `pc/CMakeLists.txt`, the server's in `pc/server/CMakeLists.txt`),
and `package.sh` refuses a build without them. A new dependency needs its text in that list: ctest `licenses`
fails until it is there and in `THIRD_PARTY_NOTICES.md`.
`recvx --version` and `recvx-server --version` print the version plus `git describe` as of the
last CMake configure.

`recomplauncher.json` (repository root) describes the game to [RecompLauncher](https://recomplauncher.com)
(docs/USER_GUIDE.md "RecompLauncher"; the format: RecompLauncher's `docs/DEVELOPERS.md`). `package.sh` puts it at the
top of every game archive, next to the program; the launcher reads it only from there. Keep it in step with the
program: ctest `launcher_manifest` checks it against the sources (the options it passes, the `recvx.ini` keys and
ranges of its settings rows, every path under `{data}`) and runs `package.sh` on made-up builds to find it in each
archive. The schema check needs the network:
`uvx check-jsonschema --schemafile https://recomplauncher.com/schema/recomplauncher.json recomplauncher.json`.
The launcher picks the archive for a PC by the words in its name (system, then `x64`/`x86_64` or `arm64`), so the
names in [Archive names and the updater](#archive-names-and-the-updater) suit it as they are: 64-bit Windows and Linux
get the 64-bit archives, arm64 Linux the arm64 one; `-debug` and `server` archives and the APK are never taken for a PC.

## Hardening flags

`cmake/hardening.cmake` (included by the game's, the server's and the hub's `CMakeLists.txt`) states the exploit
mitigations for every target and dependency instead of leaving them to the build machine's compiler (Ubuntu's GCC turns
most of them on, Arch's some, mingw-w64 none). None of them changes what the game computes (`identity_check.sh`).

| | Flags | Where |
|---|---|---|
| Stack protector | `-fstack-protector-strong` | everywhere |
| Fortified libc calls | `-U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=2` (`3` cost about 8% of the render CPU time; Ubuntu's GCC predefines it, so it is undefined first, and the configure step warns when another level is in effect, as with `CFLAGS=-Wp,-D_FORTIFY_SOURCE=3`) | everywhere but `Debug` builds and builds without a build type (it needs the optimizer) and the ASan/UBSan fuzzers (`-U_FORTIFY_SOURCE`: the sanitizer does the checking there) |
| ASLR | `-fPIE -pie` | Linux; Android: the game is a shared library |
| | `--dynamicbase`, x64 also `--high-entropy-va` | Windows |
| No executable stack or data | `-z noexecstack`; `--nxcompat` | Linux, Android; Windows |
| Full RELRO | `-z relro -z now` | Linux, Android |
| Static PIE | `-static-pie` (where the C library has it: glibc 2.26, musl; else `-static`) | `recvx-server`, `recvx-hub` |

Two exceptions, both by design:

- **The 32-bit game has no ASLR for its own image** (`build/pc/recvx`, `build-win/pc/recvx.exe`): it is linked at
  `0x30000000` (`-no-pie`, `--disable-dynamicbase`), because the EE's address aliases must be identities there
  ([ARCHITECTURE.md](ARCHITECTURE.md), "Data model and memory"). Stack, heap and the system libraries are still
  randomized, and it has every other flag. The 64-bit builds are relocated as a whole.
- **Windows**: the stack protector's and the fortified calls' functions come from the compiler's static `libssp.a`
  (or mingw-w64's own, from version 11), because every program and DLL we ship links with `-static`: no
  `libssp-0.dll` is needed. GCC for Windows has no Control Flow Guard.

`pc/tools/hardening_check.sh BINARY...` reads the built files (`readelf`, `objdump`, `strings`; nothing is run, so it
takes Windows and Android binaries too), prints one row per file and fails when a flag is missing, when a Windows file
imports a toolchain DLL, or when anything but the 32-bit game has a fixed address. Every CI job runs it on what it
packages.

```sh
pc/tools/hardening_check.sh build/pc/recvx build/pc/librecvx_biorand.so build-win/pc/recvx.exe build-server/recvx-server
```

## Continuous integration

`.github/workflows/build.yml` runs on pushes to `main`, pull requests, `v*` tags and by hand:
`linux-i686` (Ubuntu 24.04, GCC 13 multilib and the `:i386` SDL backend libraries; build, tests,
package), `windows-x86` (cross build with Ubuntu's `mingw-w64` POSIX-thread GCC; package) and
`server` (standalone builds of `pc/server` and `pc/hub`, `rdv_paths`/`rdv_nat`/`rdv_handover`, the `hub` tests,
both packages), plus the experimental
[64-bit jobs](#the-64-bit-jobs) and the [Android job](#the-android-job). A `v*` tag whose version matches
`CMakeLists.txt` (`v0.1.0`, or `v0.1.0-rc1`) also creates a GitHub release with the archives,
`SHA256SUMS` and the generated notes (the macOS and iOS packages [follow](#the-macos-and-ios-jobs)); `-rc` tags and 0.x versions are marked as pre-releases. The release fails
when `CHANGELOG.md` has no text under `## VER` (see [Release packages](#release-packages)).

The Linux jobs run every test that needs no disc, the Python ones too (`python3-numpy`, `python3-pil` for
`tools_re4`), but not the three timing-sensitive server tests nor `hub_load`/`hub_cli`. The `server` job runs those. Ubuntu 24.04 forbids
unprivileged user namespaces through AppArmor, which `rdv_nat` needs (it then skips itself): the job sets
`kernel.apparmor_restrict_unprivileged_userns=0` and loads the `veth`, `netem` and nftables modules first. Where
`unshare -rn` then works it sets `RDV_NAT_REQUIRED=1`, which turns a skip into a failure; where it does not, the
job shows a warning and `rdv_nat` is skipped. The Windows jobs build only `recvx` and never run it (no Windows
runner).

The CI Windows build is not identical to the documented local one (Arch's `mingw-w64-gcc`):

| | CI (Ubuntu 24.04) | Arch `mingw-w64-gcc` |
|---|---|---|
| GCC | 13 | 16 |
| C runtime | `msvcrt.dll` | UCRT (`api-ms-win-crt-*`) |
| Threads | POSIX (winpthreads, static) | POSIX (winpthreads, static) |

Both link statically, keep the image base `0x30000000` and the same flags; only system DLLs are
imported (`hardening_check.sh` fails the job on a toolchain DLL). The game is tested with the UCRT build: report problems that only the release build shows.

### The 64-bit jobs

`linux-x86_64_experimental` and `windows-x64_experimental` (`.github/workflows/build.yml`) are copies of
`linux-i686` and `windows-x86` with the 64-bit packages, `-DRECVX_64BIT=ON` (Windows: `cmake/mingw-x86_64.cmake`)
and `package.sh --linux64` / `--windows64`. `linux-arm64_experimental` is `linux-x86_64_experimental` on GitHub's
arm64 runner (`ubuntu-24.04-arm`, Ubuntu 24.04 with its GCC 13): a native build, no cross toolchain, the same
tests (natively, so also `net` and `rdv_fuzz`, which fail under qemu) and the same glibc 2.34 floor check (the
runner has glibc 2.39; `cmake/glibc_compat.c` keeps the binary to 2.34, as on x86-64), then
`ARM64_STRIP=strip package.sh --linuxarm64`. The release job needs all three, so a release carries their archives,
and `package.sh dist` adds the 64-bit and arm64 notes to the release notes. Windows on Arm is not built in CI.


### The Android job

`android_experimental` builds the arm64-v8a APK with Gradle (JDK 17 from `actions/setup-java`, the SDK packages
`platforms;android-35`, `build-tools;35.0.1`, `ndk;28.2.13676358`, `cmake;3.31.6` installed with the runner's
`sdkmanager`; the Gradle wrapper's JAR checked first by `gradle/actions/wrapper-validation`) and uploads
`recvx-enhanced-port-VER-android-arm64_experimental.apk` and `...-android-arm64_experimental-debug.tar.gz` (the
unstripped `libmain.so`, as the desktop `-debug` archives: `ndk-stack` / `addr2line` on crash-log addresses); the
release job needs it and publishes both with the other downloads (and in `SHA256SUMS`).

Signing: with the repository secrets `ANDROID_KEYSTORE` (the release `.jks`, base64: `base64 -w0 recvx-release.jks`),
`ANDROID_KEY_ALIAS`, `ANDROID_STORE_PASSWORD` and `ANDROID_KEY_PASSWORD` the job builds `assembleRelease` signed with
that key. Without them it builds `assembleDebug`, signed with the runner's throwaway debug key: such an APK installs,
but every build has a different key, so an update needs the old app uninstalled first (its saves in
`Android/data/...` are removed with it). On a `v*` tag a missing `ANDROID_KEYSTORE` fails the job (and with it the
release): a release never carries a debug-signed APK. Keep the release keystore safe: every later update must be
signed with it.

### The macOS and iOS jobs

`macos-arm64_experimental` builds and tests on GitHub's arm64 Mac runner and packs the `.dmg` (`package_macos.sh`);
`ios-arm64_experimental` builds the `.ipa` (`package_ios.sh`; no tests: they would need a simulator).

GitHub does not always have a free Mac (after 15 minutes: "The job was not acquired by Runner of type hosted", the job
counts as cancelled), so `release` needs neither job. On a `v*` tag `attach-macos` and `attach-ios` each wait for
`release` and their own Apple job and add that one package to the finished release; its notes, `SHA256SUMS` and other
files stay as they are (GitHub shows each file's SHA-256 on the release page), and the `-debug` archives stay with the
job's artifacts. When an Apple job fails or gets no Mac, its `attach-` job is skipped and the run is red, but the
release is out and complete for the other platforms. To add the package later:

- On the tag's run, **Re-run failed jobs** (up to 30 days after the run started), or the re-run button beside the one
  Apple job: GitHub runs that job again and the `attach-` job that depends on it, not `release` (no second release or
  Discord post). Never **Re-run all jobs**.
- Without a Mac at GitHub: build it on a Mac from the tag's commit as under [macOS](#macos) or [iOS](#ios), with
  `-DRECVX_TEST_OVERRIDES=OFF`, then
  `gh release upload vVER dist/recvx-enhanced-port-VER-macos-arm64.dmg -R aikatore/recvx-enhanced-port` (or the `.ipa`).

A package already on the release is never replaced: the upload fails. After an upload that broke off, delete the
partial file from the release first. The repository setting "immutable releases" must stay off, it forbids adding files.

### Archive names and the updater

The in-game updater (`pc/src/net/update.h`, `UPD_PLATFORM`) looks for exactly the archive of its own OS and
architecture: `-linux-i686`, `-linux-x86_64`, `-linux-arm64` (`.tar.gz`), `-windows-x86`, `-windows-x64`,
`-windows-arm64` (`.zip`); Android names `-android-arm64_experimental.apk` macOS `-macos-arm64.dmg` and iOS `-ios-arm64.ipa` (only a notice, no install). Renaming an
archive in `package.sh`, `package_macos.sh`, `package_ios.sh` or the APK in `build.yml` strands that build's installs: the `update` test compares the
names in `package.sh` and `build.yml` with the updater's.

## Dependency versions

Everything a build downloads is pinned, so a moved tag upstream changes nothing here:

- **CMake dependencies** (`FetchContent_Declare` in `pc/CMakeLists.txt` and `pc/server/CMakeLists.txt`): GitHub's
  archive of one commit (`URL .../archive/<commit>.tar.gz`, the tag as a comment) with its `URL_HASH SHA256`.
- **GitHub Actions** (`.github/workflows/build.yml`): `uses: owner/action@<commit>  # vX.Y.Z`.
- **Android**: the Gradle wrapper (checksummed, `android/gradle/wrapper/gradle-wrapper.properties`), the Android
  Gradle plugin and the SDK packages by version (`android/settings.gradle`, `android/app/build.gradle`, the
  workflow's `sdkmanager` line).

Update them before a release (and read the upstream changelogs). A CMake dependency, e.g. SDL to `release-3.4.18`:

```sh
git ls-remote https://github.com/libsdl-org/SDL.git 'refs/tags/release-3.4.18*'   # the commit (an annotated tag: the ^{} line)
curl -sL https://github.com/libsdl-org/SDL/archive/<commit>.tar.gz | sha256sum   # its SHA256
```

Put both into the `FetchContent_Declare`, the tag into the comment and into `THIRD_PARTY_NOTICES.md`, then build from
scratch (`cmake -B build-new ...`: a configure re-downloads only when the URL changed) and run ctest. SDL also needs
its Java copied into `android/` (see [Android](#android); ctest `sdl_java` checks it). An Action, e.g.
`actions/checkout` to v7.1.0: `git ls-remote https://github.com/actions/checkout.git 'refs/tags/v7.1.0*'` (the
`^{}` line if there is one), then `uses: actions/checkout@<commit>  # v7.1.0` in every job. Builds that use
`-DFETCHCONTENT_SOURCE_DIR_<NAME>=...` (or `-PrecvxDeps`) take those folders as they are: update them too.

## CMake options

| Option | Default | Meaning |
|---|---|---|
| `CMAKE_TOOLCHAIN_FILE` | none | `cmake/linux-i686.cmake` or `cmake/mingw-i686.cmake` (required for a 32-bit build on a 64-bit host); `cmake/mingw-x86_64.cmake` for the 64-bit configuration on Windows; `cmake/linux-aarch64.cmake`, `cmake/mingw-aarch64.cmake` for [arm64](#arm64) |
| `RECVX_64BIT` | `OFF` | the experimental [64-bit configuration](#64-bit-configuration) (the game, platform layer, server and tests) |
| `CMAKE_BUILD_TYPE` | `RelWithDebInfo` | `Debug`, `Release`, `RelWithDebInfo`, `MinSizeRel` |
| `RECVX_DECOMP_DIR` | `decomp` | path of the recvx-decomp checkout |
| `RECVX_VENDORED_SDL` | `ON` | build SDL 3 from source and link it statically; `OFF` uses a system SDL3 (32-bit) package |
| `RECVX_GLIBC_COMPAT` | `ON` (Linux) | run on glibc 2.34 and newer (see above) |
| `RECVX_SERVER_STATIC` | `ON` (Linux) | link `recvx-server` statically |
| `RECVX_HUB_STATIC` | `ON` (Linux) | link `recvx-hub` statically |
| `RECVX_LAYOUT_PAD` | `0` | test aid: bytes of padding before all code and data, for `pc/tools/layout_check.sh` (see [ARCHITECTURE.md](ARCHITECTURE.md#determinism)) |
| `RECVX_GLES` | `ON` on Android, else `OFF` | OpenGL ES 3.0 in place of desktop OpenGL 3.3 core by default: `host.c` asks SDL for an ES context ([Android](#android)); elsewhere `RECVX_GLES=0/1` or `--gles` choose at run time either way ([ARCHITECTURE.md](ARCHITECTURE.md#opengl-es)) |
| `RECVX_TEST_OVERRIDES` | `ON`; CI: `OFF` | test aids that would weaken a player's game: `RECVX_COOP_E2E=0`, the update redirects (`RECVX_UPDATE_GITHUB_TEST`, `RECVX_UPDATE_URL_TEST`) and BioRand's (`RECVX_BIORAND_API_TEST`, `RECVX_BIORAND_CLI_DIR_TEST`). `OFF`: these variables are ignored (`pc/src/host/test_env.h`), as in every released build; the ctest `biorand_dl` keeps them for itself |
| `RECVX_VU_PORTABLE` | `OFF` | test aid: the VU's plain C path in place of SSE2 (x86) or NEON (arm64), for comparing it with the i686 build (see [ARCHITECTURE.md](ARCHITECTURE.md#determinism-across-architectures)) |
| `MINGW_PREFIX` | `$MINGW_PREFIX` | mingw toolchain only: prefix of the cross compiler |
| `AARCH64_PREFIX` | `aarch64-linux-gnu-` | `linux-aarch64.cmake` only: prefix of the cross compiler |
| `LLVM_MINGW` | `$LLVM_MINGW` | `mingw-aarch64.cmake` only: the llvm-mingw folder |

## Tests

```sh
ctest --test-dir build --output-on-failure
```

Tests that need the disc image skip themselves (ctest reports them as skipped) unless `RECVX_ISO=<image>` is
set. Every registered test, in `pc/CMakeLists.txt` and `pc/server/CMakeLists.txt` (a comment above each says
more):

| Test | What it checks |
|---|---|
| **Emulation, renderer** | |
| `vu`, `vu_portable` | static VU code and the hand-written fast paths against the VU interpreter; `vu_portable`: the plain C paths (as on arm64) |
| `slot` | (64-bit builds) `PC_SLOT`'s side table: NULL cells dropped by a rebuild, the rebuild's threshold |
| `pc_math` | the plain C float functions (`pc_math.c`) against hashes of the i686 libm's results; runs under a cross build's emulator too |
| `gsmem` | GS memory: texture decodes and CLUT loads against per-pixel reads |
| `ntex` | the native texture queue: superseded uploads never written, the rest only when read |
| `hdpack` | HD textures decoded on the CPU (OpenGL ES without S3TC / BPTC): capped |
| `aa_tables` | SMAA's lookup textures computed at start, against SMAA's own tables |
| `native_clip` | native 3D strips as triangles: more vertices than the draw buffers hold |
| `rules` | the pure rules of the PC hooks: added enemies, dual weapons, hor+ margin meshes, warp music, "Unlock all", co-op inventory |
| `ps2_bounds` | (Linux, ASan + UBSan) the VIF xgkick and the IOP copies with sizes from data |
| `movies` | decodes every movie of the disc (disc) |
| **Files, imports, parsers** | |
| `parsers` | checked file reading: PRS rooms against the game's decoder, crafted AFS tables, `.cvxm` models, DDS / PNG headers, BioRand start-kit scripts |
| `import` | the imports: SLD, TIM2, the glTF and `.cvxm` writers on a synthetic model |
| `fileio` | UTF-8 paths and replace-on-rename saving |
| `savestore` | native save files |
| `mc` | (Linux) Memory Card mode saves through a temporary file: killed mid-save, a failed write, a save naming no room |
| `movie_fuzz`, `movie_fuzz_disc`, `chd_fuzz`, `inflate_fuzz`, `brstm_fuzz`, `cvxm_fuzz`, `zip_fuzz`, `dds_fuzz`, `room_fuzz`, `room_fuzz_disc`, `spoiler_fuzz` | (Linux, ASan + UBSan, `ctest -L fuzz`) the file parsers: hand-built regressions, then a fixed number of mutations of synthetic seeds; `movie_fuzz_disc` mutates a movie of the disc (disc) |
| **Menus, settings, texts** | |
| `bindings` | control bindings: defaults, rebinding, ini format, a virtual SDL gamepad, the key that closed a text field no press after it |
| `modern` | modern controls' direction math: camera + stick to angle, the cut hold |
| `settings` | every `recvx.ini` key has a row in the settings table or is listed |
| `menu_layout`, `menu_layout_selftest` | the new menu's tree: every settings row placed exactly once; and that the check catches a broken one |
| `menu_help`, `menu_tr` | every row of the new menu has a help line; every text it shows is translated into every language |
| `launcher_manifest` | (not Windows) `recomplauncher.json` against the sources, and at the top of every archive `package.sh` makes ([Release packages](#release-packages)); it sets none of the keys that mark `recvx.ini` as the game's own |
| `recommend` | the first start's recommended settings: an existing `recvx.ini` (every combination of the five touched keys) is never changed, a launcher's partial one only in the keys it left out, a fresh install all; the model's picks for a weak, the reference and a strong GPU |
| `recommend_check` | (disc, `RECVX_ISO`) the same with the real game: a fresh start detects and leaves Banding Reduction off, 32 existing files stay byte for byte, a launcher's keys are kept; the in-game benchmark leaves the save folder byte for byte and writes its report (`pc/tools/recommend_check.sh`) |
| `privacy_check` | (disc, `RECVX_ISO`) an older `recvx.ini`'s `coop_player_key` and `hub_identity` move to `recvx.key` (mode 600, same values, the other lines byte for byte, a second start changes nothing); a crash report names the program without its folders and says `~` for the home folder (`pc/tools/privacy_check.sh`) |
| `touch_menus` | the touch controls over the menus, the real `touch.c` fed finger events on all screen shapes we know of, sideways and upright (iPhone Duo folded and unfolded, phones, foldable, iPad, tablet), four sizes and saved layouts, turned with fingers down: no control lies over a menu or another control, a tap is one click, a drag only scrolls, a finger on a control never reaches the menu; upright the inventory's cells lie over nothing and a tap gives its item once (`tests/test_touch_menus.c`) |
| `touch_aim_check` | (disc, `RECVX_ISO`) the touch controls' aim button as a toggle in the desktop simulation: aim, turn, fire, run away, free aim, Over Shoulder, own bindings, START, a changed weapon, and what ends it (a grab, a room change, a scene) or does not (a hit); Quick Knife the same way, and the weapon that is back after it (bag, wheel, room change, death); the weapon wheel: tapped open, picked by a tap and with the stick, its pages, assigning, closing |
| `touch_doc_check` | (disc, `RECVX_ISO`) the Android touch controls in the desktop simulation: a document read page by page takes the d-pad (its arrows turn the pages, ○ closes), 1/09's close-up that waits for cancel takes it too and ○ leaves, 8/00 after the solved oil pressure puzzle waits for a direction and an arrow plays its scene (`pc/tools/touch_doc_check.sh`, [ANDROID.md](ANDROID.md#screens-that-take-input)) |
| `push_check` | (disc, `RECVX_ISO`) the analog stick pushed all the way turns the statue of 0/15 and pushes a box (fixed cameras' Modern, third and first person), and so do walking and the run button with Classic (`pc/tools/push_check.sh`, `modern_glue.c push_pad`) |
| `room_ambience_check` | (disc, `RECVX_ISO`) a room's background sound starts although the room before still faded its own out at the door: Chris's airport office into the submarine dock, the palace passage's stairs into the residence's front garden (`pc/tools/room_ambience_check.sh`, `sdfunc.c PcStopFadingBgSe`) |
| `hd_pack_dir_check` | (disc, `RECVX_ISO`) where an HD pack is found: beside the program, and started by RecompLauncher in its data folder, else beside the program (`pc/tools/hd_pack_dir_check.sh`) |
| `textgrid` | the new menu's character grid for text fields |
| `lang` | our translations against their languages' game fonts (no missing letter), as `tr()` reads them from the executable |
| `changelog` | WHAT'S NEW's lines: a made-up changelog and the real one, nothing the game's font cannot draw; the CMake version's section (`## VER`) has text, as a release needs |
| `appear` | the "You appear as" model list |
| `catalog` | the model catalog ([MODEL_CATALOG.md](MODEL_CATALOG.md)): IDs valid and unique, every model of the game's own has one, the tags and doubles agree with the game's code, ID to the game's number and back with any imports in any order |
| `catalog_list` | its export for the website: the JSON's references; no released ID changed or gone (`pc/tests/model_catalog.txt`); every model of the importers' tables has an ID; `RECVX_TEST_MODS=<mods folder>`: and every imported one |
| `variants`, `emodel` | enemy variants (the built-in table, `mods/enemies.ini`); "Enemy Models": categories, choices, picks, ini keys |
| `cast` | the cutscene cast randomizer's picks and the voice lines; which hand pieces of the original character are hidden on a model drawn in its place (`cast_piece_hide`) |
| `voice_curation` | `pc/tools/voice_curation.py` on a made-up file |
| `voice_plan`, `voice_plan_game` | `recvx --voice-plan`: refused without a disc; with it the plan's shape, the voice tool's joined sets (each said as ONE line, its later parts quiet) over several seeds and casts (also "All models": a speaker drawn as a monster makes its sounds once per set), with `RECVX_TEST_MODS=<mods folder with import/umbrella, darkside>` also with the imported models and lines; and a few scenes run headless against the plan, a joined set's later parts quiet in the game too, also after a monster's sounds (0030, "All models") (disc) |
| `placer`, `devcine` | the `--dev` object placer's file; the `--dev` cutscene log |
| **BioRand, updater** | |
| `biorand_dl`, `biorand_dl_install` | the BioRand CLI download: SHA-256, the release JSON, the URL allowlist; (Linux) the whole install from a made-up release |
| `biorand_zip` | BioRand packs from a ZIP (Android's Import BioRand Pack): made-up ZIPs imported and refused |
| `biorand_opts` | BioRand's CVX options: the golden seed strings, every row round-trips, malformed strings rejected |
| `brn_config` | native BioRand's core (`pc/biorand/core`): the JSON reader (BOM, comments, trailing commas; malformed texts refused with their line), numbers to fixed point without float, the canonical configuration (sorted, defaults filled, clamped and snapped to the step), broken definitions refused, and the shipped `pc/biorand/data/cvx_options.json` loads and round-trips |
| `brn_ui` | the EXTRA > BIORAND screen's model (`pc/src/host/brn_ui.c`): every option of the definition is on exactly one tab (the lock options only with `--dev`), what Simple hides, Min never over Max, the item shares, profile files with bad names, broken, too big or foreign contents, and their round trip |
| `spoiler` | BioRand's spoiler log: segments, keys, spots, start items; odd input |
| `update` | the update check: the URL, the server's answer, version comparison, each build's archive name against `package.sh` and CI |
| **Co-op, network** | |
| `coop`, `coop_playout` | co-op packets: malformed events of every type, transfers, the join code; the enemy playout on synthetic traces |
| `coop_fuzz` | (Linux, ASan + UBSan) the co-op receive side, 3 M mutated datagrams |
| `net` | co-op UDP socket and port mapping start/stop |
| `rdv`, `rdv_client` | co-op server protocol, server core and client state machine |
| `hub` | the co-op hub protocol (`hub_proto.c`: every message round trip and exact-size refusal, handshake keys, IDs and suffixes, cards, handoff seal/open and tampering) and the hub server core (`pc/hub`) on a fake network and clock: handshake (bad signature, cookie, version, name, replay, a repeated AUTH), the amplification rule over every clear reply, halls (automatic placement, all full, switches, reloads of `halls` / `players_per_hall`, per-hall metrics), roster, interest management, pose bounds and speed, list filters, proposals (every time-out, cooldown, busy, gone, re-handoff), moderation and the ban file, budgets, the config against the example, log privacy |
| `hub_fuzz` | (Linux, ASan + UBSan) the hub protocol and core, both directions, 300,000 inputs (~5 s) |
| `hub_sim` | (Linux, ASan + UBSan) the hub core's bookkeeping (sessions, halls, games, proposals, counters, `halls_min`) under 240 simulated clients doing everything at once, 3 % loss, reloads; 300,000 steps (~5 s); `sim_hub STEPS SEED 1` also checks that no proposal waits forever |
| `hub_cli` | (Linux) the `recvx-hub` binary end to end in a rootless network namespace: key file, config, STATUS/OPER, ban file, SIGHUP, SIGTERM (~5 s; skipped without user namespaces) |
| `hub_load` | (Linux) 200 fake players at 15 Hz in 7 halls for 5 minutes against a local `recvx-hub` in a rootless network namespace: no session lost, CPU < 10 % of a core, RSS < 32 MB, pose age p99 < 100 ms, no drops (`HUB_LOAD_SECS` shortens it; skipped without user namespaces) |
| `hub_client`, `hub_handoff` | the co-op hub client (docs/HUB.md) against the real hub core (the honest paths) and an in-test hub that lies (the hostile ones) on a fake network and clock: handshake, loss, reorder, duplicates, hub restart, NAT rebinding, stale session, version mismatch, hostile values, ghost interpolation, the fake players; two clients through join request and invite, a hub that tampers with the handoff |
| `rdv_fuzz` | (Linux) parser and state machines under AddressSanitizer/UBSan |
| `rdv_paths` | (Linux) a local server and two test clients: punched, relayed, passwords, loss (~45 s) |
| `rdv_nat` | (Linux) NAT types, delay and loss in rootless network namespaces (~45 s); skipped where user namespaces are not allowed, a failure then with `RDV_NAT_REQUIRED=1` (CI's server job) |
| `rdv_handover` | (Linux) the server's `--take-over`, `--drain`, the control socket (~35 s) |
| **Build, release** | |
| `decomp_declarations` | (Ninja) no call to an undeclared function in the decomp |
| `asm2c_ptr` | asm2c's operand registers as C pointers |
| `licenses` | every dependency CMake fetches has its licence text in the build's `licenses/` (which `package.sh` ships), every text is listed in `THIRD_PARTY_NOTICES.md` |
| `sdl_java` | `android/`'s copy of SDL's Java matches the fetched SDL's version and keeps our `recvx:` lines (the Android build stops on a mismatch, see [Android](#android)) |
| `hub_room` | the co-op hub's room RM_1900 made from a room file (a synthetic one): the entry script BgmOn2 3 and the enemies and items hidden, the frame script ended, only stairs left as triggers, the effects its scripts switch listed, nothing else changed; the lobby's light on a room with RM_5820's counts (ambients, the flicker a pulse, the fog, the vignette); files it cannot change refused; the PRS wrap round trip; nothing served while the hub is off |
| `hub_walk` | (Linux, the disc, a rootless network namespace) the hub hall's walkable floor against `hub_hall.h`'s bounds in game (`pc/tools/hub_walk_check.sh`, docs/HUB.md 6.4): 16 walks (the arcade passages through the niche under the landing, the colonnades' gaps, behind the pillars, the lanes, the stairs' front, the entrance wall, the gallery) each reach their line and are never put back on a spawn point |
| `tools_py`, `tools_re4` | the map tools' own Python tests (`pc/tools`, `pc/tools/re4`, no disc; `test_hub_room.py`: `hub_hall.h`'s boxes and 32 spawn points, with `RECVX_ISO` every spawn point clear of the hub room's walls; and the parked RPD hall recreation's budgets, entries, triggers and camera coverage; `test_perf_bench.py`: the performance benchmark's comparison on synthetic runs and its reading of the in-game benchmark's CSV); `tools_re4` needs numpy and Pillow and is left out without them |
| `cvx_map`, `cvx_map_disc` | the native BioRand's CVX map (`pc/biorand/data/cvx_map.json`, made once by `pc/tools/biorand_cvx_map.py` from BioRand classic's data): strict JSON, its schema, every item type in the catalogue, one identity per item slot, doors that name each other, the three segment ends in order; `cvx_map_disc` (the disc, `RECVX_ISO`) every exit of every room file of a door-randomized room claimed (a door, a nop range or the room's kept exits), every door's trigger, script offsets and entrance, and every item slot's it_flg and record as the room scripts bind them |
| `biorand_routing` | (`pc/biorand/routing/CMakeLists.txt`) the standalone BioRand key router: BioRand common's `TestRouting.cs`, `TestRouteSolving.cs` and `TestRoutingExamples.cs` (RE2 and RE9 graphs) ported; the solver's step budget (out of steps: no answer, `OutOfSteps`; the finder then throws `RouteOutOfSteps` unless `AcceptOutOfSteps`, the C#'s behaviour) and its interrupt (asked at 0 and every 4096 steps); golden digests of the RNG and of whole routes (equal on every platform: a deliberate change updates them); locality (an unconnected room, which renumbers every id, or a slot no key fits, moves no key) |
| `brn_keep` | the native BioRand's older runs (`tests/test_brn_keep.c`: `brn.c` with the real `brn_prune_runs`): a run a save names stays, one no save needs goes, an unreadable save or a missing folder deletes nothing, a run of another generator version still plays |
| `biorand_golden` | (`pc/biorand/CMakeLists.txt`) the native BioRand's generator without a disc (`tests/test_biorand_gen.cpp`): seeds 1, 2, 3, 42, 123456 x four configurations -> `run.json`, digested into one golden value that must be the same on every platform (a deliberate change of any decision bumps `BRN_GENERATOR_VERSION` in `capi.h` and the digest `kGolden` together); configurations normalize to one canonical text; run ids; a failing stage retried with its reason logged, the run failed after 20 attempts; the route finder under the generator (each softlock check's steps logged; out of steps a failed attempt, never an accepted route; a cancel cancels); `brn_generate` over a made-up disc (the run's folder, "already generated", cancel, a wrong disc and its `failed-<id>/generation.log`, pruning to the newest runs) |
| `biorand_presets` | the ready-made profiles in turn on 60 seeds: each generates and the independent walk reaches the end |
| `biorand_sweep` | each item and inventory option moved one step on 40 seeds: only what it may move moves, by how much; a higher rate never gives fewer of an item, every weapon has its ammo; then the lock, door and game options |
| `biorand_keys`, `biorand_locks`, `biorand_doors`, `biorand_doors_locks` | 60, 30, 100 and 40 seeds (plain, with locks, with door rando, with both): every seed generates, and an independent walk through `run.json`'s doors and locks reaches every key and the end |
| `biorand_disc` | with `RECVX_ISO` (skipped without): the written rooms parse and give what `run.json` says, everything else is the disc's; the door writer; the compression on all 205 room files |
| `modpack` | `mod.ini`: malformed lines, `[locks]`, the defaults of a pack without one; the behaviours only while a game plays the pack |
| `biorand_tool` | the standalone `recvx-biorand`: exit codes (usage, config, a missing disc with its log); with `RECVX_ISO` a run from the disc and "already generated" the second time |
| `biorand_lint` | no `float`, `double`, `<random>`, `rand()`, unordered containers, `std::hash`, clocks or `time()` in the generator's decision code (`pc/biorand/core`, `cvx`, `routing`; comments and strings left out) |

Not ctests (they need the disc image, a GPU and more): `pc/tools/hands_check.sh OUT` (with a Darkside Chronicles import,
`DSC_IMPORT`, or its disc, `DSC_DISC`; `RECVX_BIN` for the x86_64 build) plays the player, the cutscene double and the
cutscene cast as imported models with hands of their own and fails when an original character's hand piece is drawn
with them (the test aid `RECVX_HANDS_CHECK`); the other `pc/tools/*_check.sh` are described on the pages of their
features. `pc/tools/scene_sweep.py OUT` plays all 541 cutscenes and lists crashes and stalls:
[DEV_TOOLS.md](DEV_TOOLS.md#all-scenes-sweep-pctoolsscene_sweeppy). `pc/tools/perf_bench.py` (suites `quick`, `full`, `android`; `bench BIN_A BIN_B`, `compare RUN_A RUN_B`) is the
performance regression benchmark: [DEV_TOOLS.md](DEV_TOOLS.md#performance-benchmark-pctoolsperf_benchpy).

`ctest -E 'rdv_paths|rdv_nat|rdv_handover|hub_load|hub_cli'` leaves out the timing-sensitive server tests (CI runs
them in its `server` job only). Determinism and rendering comparisons that need the disc image and a GPU are described in
[ARCHITECTURE.md](ARCHITECTURE.md#determinism).

## Compiler warnings

The decomp's own sources compile with `-w` (unchanged code), except that calling an undeclared
function is an error (a `float` argument goes as a `double`, a `char`, `float` or 64-bit result is
read wrongly). `-w` also hides `-Werror=...`, so this is GCC 14's default error for it, kept by
leaving out `-fpermissive`; with GCC 13 the ctest `decomp_declarations`
(`pc/tools/decomp_warnings.py --declarations build`) finds them. The port's code (`pc/glue`,
`pc/src`) compiles with `-Wall`. `pc/tools/decomp_warnings.py [build dir]` recompiles the decomp with return-value and
uninitialized-variable warnings and regenerates [docs/dev/missing-returns.txt](dev/missing-returns.txt)
and [docs/dev/uninitialized-locals.txt](dev/uninitialized-locals.txt).
