# Building & Dependency Guide

Elysium Engine uses **C++20** and **CMake 3.20+**, with a zero-submodule dependency layout inspired by Blender's `extern/` + `LIBDIR` model.

---

## 1. Two-Tier Dependency Architecture

Dependencies are split cleanly between small vendored UI libraries and larger system/SDK packages:

```text
ElysiumEngine/
├── extern/                              # Tier 1: Vendored directly in repo
│   ├── CMakeLists.txt                   # Builds static `imgui` and `ImGui-SFML` targets
│   ├── imgui/                           # Dear ImGui v1.91.5 (docking branch)
│   └── imgui-sfml/                      # ImGui-SFML binding (uses imconfig-SFML.h)
└── cmake/platform/                      # Tier 2: Out-of-tree SDK resolution
    ├── platform_unix.cmake              # Auto-detects ../lib/<os>_<arch> on Linux & macOS
    ├── platform_win32.cmake             # Auto-detects ../lib/windows_x64 on Windows
    └── platform_dependencies.cmake      # LIBDIR -> CMAKE_PREFIX_PATH -> find_package -> FetchContent
```

### Tier 1: Vendored Source (`extern/`)
- **Dear ImGui (`v1.91.5`)** and **ImGui-SFML** are checked directly into `extern/` and compiled via `add_subdirectory(extern)` in [`CMakeLists.txt`](../../CMakeLists.txt).
- `imgui` is compiled as a static library with `IMGUI_USER_CONFIG="imconfig-SFML.h"`.
- `ImGui-SFML` links against `imgui`, `SFML::Graphics`, `SFML::Window`, `SFML::System`, and OpenGL (`OpenGL::GL` on Linux/Windows, `-framework OpenGL` on macOS, plus `imm32` on MinGW).

### Tier 2: Out-of-Tree SDK Resolution (`ELYSIUM_LIBDIR` -> `find_package` -> `FetchContent`)
1. **Default `LIBDIR` Discovery**:
   - On Unix ([`cmake/platform/platform_unix.cmake`](../../cmake/platform/platform_unix.cmake)), CMake checks for a sibling directory `../lib/<platform_dir>` relative to the repo root:
     - Linux: `../lib/linux_x64` or `../lib/linux_arm64`
     - macOS: `../lib/macos_arm64` or `../lib/macos_x64`
   - On Windows ([`cmake/platform/platform_win32.cmake`](../../cmake/platform/platform_win32.cmake)), CMake checks `../lib/windows_x64`.
   - You can also specify a custom SDK root explicitly with `-DELYSIUM_LIBDIR=/path/to/lib`.
2. **`CMAKE_PREFIX_PATH` Injection** ([`cmake/platform/platform_dependencies.cmake`](../../cmake/platform/platform_dependencies.cmake)):
   - If `ELYSIUM_LIBDIR` exists, CMake prepends `${ELYSIUM_LIBDIR}/sfml`, `${ELYSIUM_LIBDIR}/spdlog`, and `${ELYSIUM_LIBDIR}` to `CMAKE_PREFIX_PATH`.
3. **`find_package` Resolution**:
   - Searches for `SFML 3` (`Graphics`, `Window`, `System`, `Audio`) and `spdlog`.
   - Works seamlessly with system-installed packages (e.g., Arch `pacman`, Homebrew) or a custom `CMAKE_PREFIX_PATH`.
4. **`FetchContent` Fallback**:
   - If `SFML 3` is not found locally, CMake fetches `SFML` tag `3.1.0` (`GIT_SHALLOW TRUE`, `SFML_BUILD_AUDIO=ON`, `SFML_BUILD_NETWORK=OFF`).
   - If `spdlog` is not found locally, CMake fetches `spdlog` tag `v1.15.3` (`GIT_SHALLOW TRUE`, `SPDLOG_BUILD_SHARED=OFF`).

---

## 2. Step-by-Step Build Instructions

### Arch Linux
Install build tools, X11/OpenGL/audio development libraries, and native file dialog support (`zenity` or `kdialog`):

```bash
sudo pacman -S --needed base-devel cmake ninja git \
  libx11 libxrandr libxcursor libxi systemd-libs mesa \
  freetype2 flac libvorbis openal zenity
```

Configure and build:
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

### Ubuntu / Debian Linux
Install required packages (Ubuntu 24.04+ / Debian with GCC 11+ or Clang 13+):

```bash
sudo apt update
sudo apt install -y build-essential cmake ninja-build git \
  libx11-dev libxrandr-dev libxcursor-dev libxi-dev libudev-dev \
  libgl1-mesa-dev libfreetype-dev libflac-dev libvorbis-dev \
  libopenal-dev libogg-dev zenity
```

Configure and build:
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

> **Note (Linux Wayland/X11 & File Dialogs)**: `FileDialog` shells out to `zenity` (with a `kdialog` fallback). Install at least one of them so `New Project...`, `Open Project...`, and `Import from Disk...` work at runtime.

### Windows (MSVC)
Prerequisites:
- **Visual Studio 2022** (with *Desktop development with C++* workload) or Build Tools for Visual Studio.
- **CMake 3.20+** and **Ninja** (either standalone or from the VS Developer Command Prompt).

From **x64 Native Tools Command Prompt for VS 2022**:
```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

If using prebuilt SDKs in `../lib/windows_x64` or a custom directory:
```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DELYSIUM_LIBDIR=C:\libs\elysium_win64
cmake --build build --parallel
```

Alternatively, with the Visual Studio multi-config generator:
```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
```

When `SFML::Graphics` is linked as a shared library on Windows, `CMakeLists.txt` automatically copies `SFML::Graphics`, `SFML::Window`, `SFML::System`, and `SFML::Audio` runtime DLLs next to `ElysiumApp.exe` in `build/bin/`.

### macOS
Install Xcode Command Line Tools, CMake, and Ninja:
```bash
xcode-select --install
brew install cmake ninja
```

Configure and build:
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

If you installed `sfml` and `spdlog` via Homebrew (ensure SFML 3.x is installed):
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$(brew --prefix)"
cmake --build build --parallel
```

---

## 3. CMake Options & Targets

| Option / Flag | Default | Description |
|---|---|---|
| `CMAKE_BUILD_TYPE` | `Release` | `Debug`, `Release`, `RelWithDebInfo`, or `MinSizeRel`. |
| `ELYSIUM_LIBDIR` | Auto (`../lib/<platform>`) | Path to prebuilt `sfml/` and `spdlog/` SDKs. |
| `BUILD_TESTING` | `OFF` | Builds 20 unit test executables (`test/*Test.cpp`) + `PhysicsBenchmarkQuick` CTest. |
| `BUILD_BENCHMARKS` | `OFF` | Builds `PhysicsBenchmark` (`test/PhysicsBenchmark.cpp`). |
| `ELYSIUM_DIST` | `OFF` | Compiles out all `ELYSIUM_*` and `ELYSIUM_CORE_*` logging macros. |

### Useful Custom Targets
- **`ElysiumApp`** — Main editor/sandbox application (`build/bin/ElysiumApp`).
- **`run`** — Builds and launches `ElysiumApp` (`cmake --build build --target run`).
- **`format`** — Runs `clang-format -i` across `engine/`, `app/`, and `test/` (`cmake --build build --target format`).

### Running Tests
```bash
cmake -S . -B build-test -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build-test --parallel
ctest --test-dir build-test --output-on-failure
```

### `GNUmakefile` Shortcuts (Linux / macOS)
The root [`GNUmakefile`](../../GNUmakefile) wraps CMake + Ninja into `build/<platform>-<config>-ninja/`:
```bash
make ninja         # Build Release with Ninja
make ninja-debug   # Build Debug with Ninja
make test          # Build and run all CTest suites
make run           # Build and launch ElysiumApp
make format        # Format sources with clang-format
make lint          # Run clang-tidy using compile_commands.json
make info          # Print detected platform, paths, and tools
```

---

## 4. Precompiled Header (`elypch.hpp`) Notes

Elysium accelerates clean and incremental builds using CMake's `target_precompile_headers` with [`engine/core/include/elypch.hpp`](../../engine/core/include/elypch.hpp):

- **Engine Compilation**: [`engine/CMakeLists.txt`](../../engine/CMakeLists.txt) attaches `elypch.hpp` to `ElysiumEngine` as `PRIVATE`.
- **Application Reuse**: Root [`CMakeLists.txt`](../../CMakeLists.txt) shares the compiled PCH with `ElysiumApp` via `target_precompile_headers(ElysiumApp REUSE_FROM ElysiumEngine)`.
- **What Is Included**:
  - Windows macro guards (`NOMINMAX`, `WIN32_LEAN_AND_MEAN`).
  - Stable C++20 STL headers (`<vector>`, `<string>`, `<unordered_map>`, `<memory>`, `<filesystem>`, `<algorithm>`, `<cmath>`, `<mutex>`, `<random>`, etc.).
  - Core third-party headers (`<spdlog/spdlog.h>`, `<SFML/Graphics.hpp>`, `<SFML/System.hpp>`, `<SFML/Window.hpp>`, `<imgui.h>`) and `"Log.h"`.
- **Runtime Font Asset**: A `POST_BUILD` step automatically copies `assets/fonts/Roboto-Medium.ttf` next to `ElysiumApp` so the editor UI font resolves when launching from the build directory.
