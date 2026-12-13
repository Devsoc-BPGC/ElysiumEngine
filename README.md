# Elysium Engine

> A modular **C++20** 2D game engine and dockable editor built on **SFML 3.2**, **Dear ImGui** (docking branch), and a custom 2D rigid-body physics engine.

Elysium separates game simulation from editor tooling through a layered application loop, an off-screen viewport pipeline, persistent `.elyproj` projects, non-destructive `.elymeta` sprite metadata, and a Blender-inspired dependency layout (`extern/` + `ELYSIUM_LIBDIR`).

---

## Feature Status

### Implemented
- **Application & Layer Stack**: Master game loop (`Application`), `sf::RenderWindow` wrapper (`Window`), typed zero-allocation `EventDispatcher`, and `Layer` / `Overlay` stack.
- **Project Hub & `.elyproj` Projects**: Startup launcher (`ProjectHubPanel`) with recent-project persistence (`RecentProjectsManager`), OS-native folder/file dialogs (`FileDialog`), CLI project launch (`ElysiumApp path/to/project.elyproj`), and isolated project workspaces (`Assets/`).
- **Dockable Editor Workspace**: Dear ImGui `v1.91.5` (docking) workspace with per-project `imgui.ini` persistence and modular `EditorPanel`s:
  - **Scene Viewport** (off-screen `sf::RenderTexture`, pan/zoom `EditorCamera`, infinite X/Y world axes, zoom-adaptive snap grid, mouse entity picking, and Blender-style 2D `TransformGizmo`).
  - **Game Preview** (aspect-ratio letterboxed preview driven by the active primary `CameraComponent` or fallback `GameCamera`).
  - **Scene Hierarchy** (search filter, parent-child reparenting via drag-and-drop, duplicate/unparent/delete).
  - **Entity Inspector** (live editing for `Transform`, `RigidBody2D`, `Collider2D`, `SpriteRenderer`, `AudioSourceComponent`, and `CameraComponent`, plus `AssetPickerModal`).
  - **Content Browser** (directory tree, thumbnail grid, auto-refresh watcher, drag-and-drop asset payloads).
  - **Sprite Editor & `.elymeta`** (non-destructive sidecar metadata, interactive region creation/resizing, normalized pivots, 9-slice border guides, and Grid Slicing by cell size or cell count).
  - **Toolbar, Console & Stats**: Play/Pause/Step simulation over a cloned runtime `Scene`, `spdlog` console sink, and FPS/frame-timing profiler.
- **Undo/Redo Command Stack**: `CommandHistory` (`Ctrl+Z` / `Ctrl+Y` / `Ctrl+Shift+Z`) with UUID-backed commands, continuous drag coalescing, and automatic locking during Play mode.
- **2D Physics Engine**: Semi-implicit Euler rigid-body dynamics, Spatial Hash Grid broadphase (`BroadPhase`), SAT narrowphase (`SAT` / `NarrowPhase`) for sphere, box, and convex polygon colliders, Coulomb friction, and `PhysicsBenchmark`.
- **Audio Subsystem**: `AudioEngine` sound pool + streaming music (`sf::Music`) and 3D spatialized `AudioSourceComponent`.
- **Scripting C++ Wrapper API**: Godot-style safe `Entity` handles (`std::weak_ptr`), `Elysium::Script` lifecycle hooks, and world/input helpers (`engine/scripting/`).

### Planned / In Progress
- **Scene Serialization (`.elyscene`)**: `File -> Open Scene...`, `Save Scene`, and `Save Scene As...` menu entries are currently UI placeholders; full YAML scene serialization via `yaml-cpp` is planned.
- **9-Slice Runtime Rendering**: `SpriteRegion::Border` margins are authored and saved in `.elymeta`, while `SimpleRenderer` currently draws cropped `sf::Sprite` texture rects without 9-slice mesh stretching.
- **Batched `Renderer2D` & `EnTT` ECS**: Tracked in [`PLAN.md`](PLAN.md).
- **Lua Scripting (`sol2`)**: Planned language binding layer on top of `ScriptEngine`.

---

## Quick Start

### Prerequisites
- **Compiler**: C++20 compiler (GCC 11+, Clang 13+, or MSVC 2022+)
- **Build Tools**: CMake 3.20+, Ninja (recommended)
- **Linux System Libraries** (for SFML 3 / OpenGL / native file dialogs):
  - **Ubuntu / Debian**: `build-essential cmake ninja-build libx11-dev libxrandr-dev libxcursor-dev libxi-dev libudev-dev libgl1-mesa-dev libfreetype-dev libflac-dev libvorbis-dev libopenal-dev zenity`
  - **Arch Linux**: `base-devel cmake ninja libx11 libxrandr libxcursor libxi systemd-libs mesa freetype2 flac libvorbis openal zenity`

> **No Git Submodules Required**: Dear ImGui (`v1.91.5`) and ImGui-SFML live directly under `extern/`. `SFML 3` and `spdlog` resolve automatically via `ELYSIUM_LIBDIR`, `find_package`, or `FetchContent` fallback.

### Build & Run

#### Linux / macOS (CMake + Ninja)
```bash
git clone https://github.com/Devsoc-BPGC/ElysiumEngine.git
cd ElysiumEngine

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

Or using the top-level [`GNUmakefile`](GNUmakefile):
```bash
make ninja      # Configure & build Release in build/<platform>-release-ninja
make test       # Build & run CTest suite
```

#### Windows (MSVC + Ninja or Visual Studio)
```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```
*(See [Building & Dependency Guide](docs/getting-started/building.md) for prebuilt `ELYSIUM_LIBDIR`, Visual Studio generator, and Linux/macOS package details.)*

### Launching the Editor
- **Open Project Hub** (browse recent projects or create/open a `.elyproj`):
  ```bash
  ./build/bin/ElysiumApp
  ```
- **Open a Project Directly from CLI** (bypasses Project Hub):
  ```bash
  ./build/bin/ElysiumApp path/to/MyGame/MyGame.elyproj
  ```

---

## Documentation Index

| Document | Description |
|---|---|
| [Building & Dependency Guide](docs/getting-started/building.md) | Two-tier `extern/` + `ELYSIUM_LIBDIR` architecture, OS build steps, CMake flags, and `elypch.hpp` PCH notes. |
| [Editor Interface & Navigation](docs/editor/interface-and-navigation.md) | Project Hub flow, `.elyproj` structure, workspace panels, gizmos, and full keyboard/mouse shortcuts. |
| [Sprite Editor & `.elymeta` Workflow](docs/editor/sprite-editor.md) | Non-destructive `.elymeta` sidecars, region cropping, normalized pivots, 9-slice borders, and Grid Slicing. |
| [Engine Architecture & Contributor Guide](docs/architecture/engine-architecture.md) | Core systems (`UUID`, transform hierarchy, cameras, `CommandHistory`, 2D physics) and contributor conventions. |
| [Physics Benchmark Guide](docs/PHYSICS_BENCHMARK.md) | CLI flags, scaling sweeps, and JSON/CSV regression testing for `PhysicsBenchmark`. |
| [Development Plan (`PLAN.md`)](PLAN.md) | Long-term architecture notes and roadmap. |

### Module References
- [`engine/core/README.md`](engine/core/README.md) — Application, Window, LayerStack, Scene, GameObject, Renderer
- [`engine/editor/README.md`](engine/editor/README.md) — EditorLayer, Panels, Scene Viewport vs. Game Preview
- [`engine/physics/README.md`](engine/physics/README.md) — RigidBody, Colliders, BroadPhase, NarrowPhase, SAT
- [`engine/events/README.md`](engine/events/README.md) — Type-safe Event hierarchy & EventDispatcher
- [`engine/scripting/README.md`](engine/scripting/README.md) — High-level C++ Gameplay Scripting API

---

## License

Elysium Engine is licensed under the [MIT License](LICENSE).
