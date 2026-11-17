# Building MacMDV

## Quick Start

```bash
cd <path-to-macmdv>
./build.sh                  # Builds for this Mac's architecture and runs the tests
open build/MacMDV.app       # Launch the app
```

Run `./build.sh --help` for the full set of options.

## Requirements

- macOS 12.0 or newer
- Apple silicon (arm64) or Intel (x86_64)
- CMake 3.24+ (`brew install cmake`)
- Xcode command line tools: `xcode-select --install`
- Full Xcode, for `./build.sh --xcode` only
- Network access on the first configure: CMake downloads MD4C

## MD4C

MD4C is fetched by CMake `FetchContent` at the same pinned commit and SHA-256
as WinMDV:

```
https://codeload.github.com/mity/md4c/tar.gz/7fc1815a5eeba2af7d6120a76202bf59f3b6e6e4
SHA256 924d9a5443b7fa44a341feb027ae7bfd5db7696278920b17474799dce06ed959
```

A mismatching download fails the configure. MD4C is the only third party
code in the app; everything else ships with macOS.

## Building for Different Architectures

```bash
./build.sh              # this machine's own architecture - the default
./build.sh --arm        # Apple silicon, arm64
./build.sh --intel      # Intel, x86_64
./build.sh --universal  # One fat binary that runs on either Mac
./build.sh --xcode      # build-xcode/macmdv.xcodeproj
./build.sh --clean      # delete the build directory first
```

`ARCH`, `BUILD_DIR` and `CONFIG` environment variables override the flags.
Run `--universal` before giving the app to an Intel Mac: a single
architecture build cannot catch the places where the two differ (`BOOL` is
`bool` on arm64 and `signed char` on x86_64).

Check the result with `lipo -info build/MacMDV.app/Contents/MacOS/MacMDV`;
`build.sh` prints it at the end.

## Application Icon

The artwork is WinMDV's icon, unchanged:

- `assets/macmdv.svg` is a byte-for-byte copy of WinMDV's `src/winmdv.svg`.
  It is the master; do not edit it.
- `assets/macmdv.png` is that SVG rendered at 1024 x 1024 with librsvg:

  ```bash
  rsvg-convert -w 1024 -h 1024 assets/macmdv.svg -o assets/macmdv.png
  ```

  It is committed, so a Mac build needs no SVG tools. Re-run the command
  only if the SVG changes.

At build time CMake makes `MacMDV.iconset` from the PNG with `sips -z`
(16, 32, 64, 128, 256, 512 and 1024 pixel images, the `@2x` variants
included), packs it with `iconutil -c icns` into `MacMDV.icns`, and copies
that into `MacMDV.app/Contents/Resources`. `Info.plist` names it as
`CFBundleIconFile`. Both tools are part of macOS.

## Running

```bash
open build/MacMDV.app                       # the normal way
open -a build/MacMDV.app notes.md other.md  # open files, as the Finder does
build/MacMDV.app/Contents/MacOS/MacMDV notes.md
```

Command line options, as WinMDV's:

| Option | Meaning |
| --- | --- |
| `--profile <folder>` | Use `<folder>/settings.ini` instead of `~/Library/Application Support/MacMDV/settings.ini` |
| `--smoke-test` | Self-check against the given file; saves no settings |
| `--report <file>` | With `--smoke-test`: write PASS/FAIL there and quit, exit code 0 or 1 |
| `--version`, `--help` | Print and exit |

Smoke test:

```bash
build/MacMDV.app/Contents/MacOS/MacMDV --smoke-test --report smoke.txt README.md
echo $?; cat smoke.txt
```

To make MacMDV available from "Open With" in the Finder, copy it to
`/Applications` (Launch Services registers it on first launch). It declares
Markdown documents (`net.daringfireball.markdown`; `.md`, `.markdown`) with
the Viewer role at Alternate rank, so it never takes over the default
editor.

## Portable Core on Linux

`CMakeLists.txt` enables `OBJCXX` and the app target only on Apple. Elsewhere
it builds MD4C, `macmdv_core` and the tests, with
`-Wall -Wextra -Wpedantic -Werror`:

```bash
cmake -S . -B build-linux -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux -j
ctest --test-dir build-linux --output-on-failure
```

Without CMake:

```bash
gcc -O2 -c <md4c>/src/md4c.c <md4c>/src/entity.c
g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -DMACMDV_VERSION=\"1.0.0\" \
    -I src -I <md4c>/src src/core/*.cpp tests/DocumentTests.cpp md4c.o entity.o \
    -o DocumentTests && ./DocumentTests
```

(likewise `SettingsTests.cpp` and `TabModelTests.cpp`).
