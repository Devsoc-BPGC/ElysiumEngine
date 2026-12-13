# Editor Interface & Navigation Guide

This guide covers launching a project from the **Project Hub**, navigating the dockable **Workspace**, manipulating entities in the **Scene Viewport**, and using all keyboard and mouse shortcuts.

---

## 1. Startup Flow: Project Hub & `.elyproj`

### Launching Elysium
- **Default Launch (`./build/bin/ElysiumApp`)**: Opens a compact, centered, non-resizable **Project Hub** window (`820 x 520` px) so tiling window managers and Wayland compositors float it cleanly.
- **Direct CLI Launch (`./build/bin/ElysiumApp path/to/MyGame.elyproj`)**: Skips the Project Hub and opens directly into the `1280 x 720` resizable **Workspace** window. If loading the `.elyproj` fails, Elysium falls back to the Project Hub with an error banner.

### Project Hub Features (`ProjectHubPanel`)
- **Recent Projects List**: Tracks up to `25` recently opened or created projects via `RecentProjectsManager`, sorted by most-recently-opened timestamp. Stored in:
  - **Linux**: `$XDG_CONFIG_HOME/Elysium/recent_projects.txt` (or `~/.config/Elysium/recent_projects.txt`)
  - **Windows**: `%APPDATA%/Elysium/recent_projects.txt`
  - **macOS**: `~/Library/Application Support/Elysium/recent_projects.txt`
- **Search & Card Actions**:
  - Search recent projects by name or path.
  - Click a valid project card to open it, click **Open Folder** to reveal it in your OS file explorer, or click **Remove** to drop it from recents.
  - Missing `.elyproj` entries display a `[Missing]` badge with **Locate...** (relink to a moved `.elyproj`), **Remove**, and a **Clear Missing** header button.
  - Right-click any card for context actions (`Open Project`, `Relocate...` / `Locate...`, `Open Folder in Explorer`, `Remove from Recents`).
- **Open Project...**: Opens the native OS file picker (`FileDialog::OpenFile`) filtered to `*.elyproj`.
- **+ New Project**: Opens the **Create New Project** modal (Project Name, Base Directory with `Browse...`, and live path preview).

### `.elyproj` Project Directory Layout
Creating a project from the Project Hub initializes a blank project scaffold (no template presets are currently included):

```text
<BaseDirectory>/<ProjectName>/
├── <ProjectName>.elyproj          # Project configuration file
├── imgui.ini                      # Per-project ImGui docking layout (saved on workspace use)
└── Assets/
    ├── Audio/
    ├── Scenes/
    │   └── Main.elyscene          # Default empty scene scaffold
    ├── Scripts/
    └── Textures/
```

Example `<ProjectName>.elyproj`:
```yaml
# Elysium Engine Project File
# Version: 1.0
Project:
  Name: MyProject
  AssetDirectory: Assets
  StartScene: Scenes/Main.elyscene
```

> **Note**: Selecting **File -> Switch Project / Project Hub** saves your project's `imgui.ini`, unloads `AssetManager`, resets the workspace scene, and returns to the Project Hub.

---

## 2. Main Menu Bar (`EditorLayer`)

| Menu | Items & Current Status |
|---|---|
| **File** | `New Project...`, `Open Project...`, `Save Project`, `Switch Project / Project Hub`, `New Scene` (`Ctrl+N`), `Open Scene...` *(UI stub)*, `Save Scene` *(UI stub)*, `Save Scene As...` *(UI stub)*, `Exit` |
| **Edit** | `Undo <Action>` (`Ctrl+Z`), `Redo <Action>` (`Ctrl+Y`), `Delete Selected Entity` (`Del`), `Deselect` |
| **Scene** | `Play Simulation` (`Space`), `Pause Simulation`, `Single Frame Step`, `Reset Camera View`, `Clear All Objects` |
| **Entities** | `Create Empty Entity`, `Create Rigid Body`, `Create Audio Source`, `Create Camera` |
| **View** | Toggle visibility for `Toolbar`, `Scene Viewport`, `Game Preview`, `Scene Hierarchy`, `Content Browser`, `Console`, `Entity Inspector`, `Stats & Profiler`, `Sprite Editor`, plus `Reset Layout` |
| **Options** | `Theme` (`Elysium Dark`, `ImGui Classic`, `ImGui Light`), `Snap to Grid` (`E`), `Show Reference Grid`, `Show Origin Axes`, `Show Debug Grid`, `Show Colliders`, `Show AABBs`, `Show World Boundary` |

> **Scene Serialization Status**: `File -> Open Scene...`, `Save Scene`, and `Save Scene As...` currently log to the Console and do not yet read/write `.elyscene` entity data.

---

## 3. Workspace Panels

By default, **Reset Layout** arranges the workspace into five docked regions:
- **Top Center Strip**: `Toolbar` (no tab bar, docking over it disabled)
- **Center**: `Scene Viewport` and `Game Preview` (tabbed together; `Scene Viewport` active by default)
- **Left Upper**: `Scene Hierarchy`
- **Left Lower**: `Content Browser`
- **Right**: `Entity Inspector`
- **Bottom**: `Console`
- **Closed by Default**: `Stats & Profiler` and `Sprite Editor` (open via **View** menu or Texture Inspector/Content Browser)

### Toolbar (`ToolbarPanel`)
- **Mode Badge**: `[EDIT MODE]`, `[PLAYING]`, `[PAUSED]`, or `[STEPPING]`.
- **Transform Gizmo Tools**: `Move (G)`, `Rotate (R)`, `Scale (S)` (clicking an active tool toggles gizmos to `None`).
- **Coordinate Space**: `[World] (W)` / `[Local] (W)`.
- **Grid & Snapping**:
  - `Grid: ON / OFF` — Toggles the viewport reference grid independently.
  - `Snap: ON / OFF (E)` — Toggles grid/angle/scale snapping (`SetSnapEnabled` also turns the reference grid ON when enabling snap and OFF when disabling snap).
  - **Snap Step Combo**: Presets (`0.25 m`, `0.50 m`, `1.00 m`, `2.00 m`) or custom drag value.
  - **`...` Snap Settings Popup**: Configures `Grid / Move Step (m)` (default `1.00 m`), `Rotate Step` (default `15.0 deg`), and `Scale Step` (default `0.10`).
- **Simulation Controls**: `Play` / `Stop`, `Pause` / `Resume`, and `Step` (advances a single `1/60 s` physics/scene step and pauses).

### Scene Viewport (`SceneViewportPanel`)
- **Off-Screen Target**: Renders into a dynamically resized `sf::RenderTexture` at `50 px/m` (`EditorContext::pixelsPerMeter`).
- **Infinite X/Y World Axes & Zoom-Adaptive Grid** (Edit Mode):
  - Red horizontal X-axis at `y = 0` and green vertical Y-axis at `x = 0` (`ShowAxes`).
  - Zoom-adaptive reference grid (`ShowGrid`): starts at `GridSnapSize` and automatically steps up (`2x`, `5x`, `10x`) whenever screen spacing drops below `8 px`, fading minor lines smoothly while highlighting every 5th line as a major line.
- **Edit Mode vs. Play Mode**:
  - **Edit Mode**: Driven by `EditorCamera` (`center` defaults to `{8.0, 6.0}` m, zoom `5%` to `2000%`). Displays camera frustum gizmos (cyan wireframe + top direction notch), physics debug overlays, golden-yellow (`#FFD700`) selection highlight, and the interactive `TransformGizmo`.
  - **Play Mode**: `EditorLayer` clones the edit scene (`Scene::Clone()`) into `runtimeScene` and locks `CommandHistory`, leaving your edit scene untouched. If the active scene has a `Primary` `CameraComponent`, the viewport renders through that camera using its `ClearColor` and hides editor gizmos/grid/axes; otherwise it falls back to `EditorCamera`.
- **Top-Left HUD Overlay**: Displays camera world coordinates (`m`), zoom percentage, and a **Reset View** button (or `[Play Mode - Camera]` + entity name when playing with a primary camera).
- **Direct Mouse Picking**: Left-clicking inside the viewport unprojects screen coordinates to world meters (`EditorCamera::ViewportToWorld`) and calls `SimpleRenderer::PickEntity()` (testing oriented sprite bounds, physics colliders, camera bounds, and fallback centroids, prioritizing higher Z-depth and later draw order). Clicking empty space clears the selection.

### Game Preview (`GamePreviewPanel`)
- Displays the player's view (from `runtimeScene` while playing, or the edit scene otherwise).
- Resolves the scene's `Primary` `CameraComponent` (or falls back to `GameCamera` with a `NO PRIMARY CAMERA (Default View)` indicator).
- Letterboxes output to `16:9`, `16:10`, `4:3`, or `Free (fill panel)` from the right-click context menu (aspect ratio is locked if `CameraComponent::FixedAspectRatio` is checked).
- Automatically opens and focuses when **Play** is pressed.

### Scene Hierarchy (`SceneHierarchyPanel`)
- **Filter**: Real-time substring search (`ImGuiTextFilter`); switches to a flat list while active and restores the nested tree when cleared.
- **Entity Creation**:
  - **`+ Add Entity`** button: `Empty Entity`, `Create Rigid Body`, `Create Audio Source`.
  - **Right-click empty space**: `Create Empty Entity`, `Create Ball`, `Create Camera`.
- **Parent-Child Nesting**:
  - Drag any entity onto another entity to parent it (cycles and self-parenting are prevented, and changes are recorded as `ReparentEntityCommand`).
  - Drag a child entity onto empty hierarchy space (or right-click -> **Unparent Entity**) to detach it back to root level.
- **Entity Context Menu** (right-click item): `Duplicate Entity`, `Unparent Entity` (if parented), `Delete Entity`.

### Entity Inspector (`EntityInspectorPanel`)
Displays and edits all components on `context.selectedEntity`:
- **Entity Header**: Editable `Entity Name` (Undo/Redo), `Active` checkbox (Undo/Redo), and read-only 64-bit `Entity ID` (`UUID`).
- **Transform**: `Position (m)`, `Rotation (deg)` around Z, and `Scale`. Edits coalesce on slider release into `TransformCommand` and call `entity.SyncTransform()`.
- **RigidBody2D**: `Is Static`, `Mass (kg)`, `Linear Velocity (m/s)`, `Angular Velocity (rad/s)`, `Restitution`, `Friction`, and `Remove RigidBody`.
- **Colliders**: Lists each `Sphere` (`Radius (m)`) or `Box` (`Half Extents (m)`) collider with local `Offset (m)` and a red `X` remove button.
- **Sprite Renderer**:
  - `Transform Offsets` (`Position Offset`, `Rotation Offset`, `Scale Offset`, `Pivot Anchor`).
  - `Shape` (`Box / Rectangle` or `Circle / Sphere`), `Size (m)` / `Radius (m)`, `Tint Color`.
  - `Texture Slot`: Thumbnail preview, click to open `AssetPickerModal`, drag-and-drop target from Content Browser, `X` clear button, and **Sprite Editor...** button.
  - `Sprite Region` selector (when `.elymeta` defines regions), `Use Region Pivot`, and `Smooth Filtering`.
- **Audio Source**: `Audio Clip Slot` (`AssetPickerModal` + drag-and-drop + `X`), `Sound Path`, live `Play`/`Pause`/`Stop` preview, `Volume`, `Pitch`, `Play On Awake`, `Loop`, and `Spatial Audio (3D)` (`Min Distance`, `Attenuation`).
- **Camera**: `Size` (vertical orthographic meters), `Near Clip`, `Far Clip`, `Primary`, `Fixed Aspect Ratio` (+ `Aspect Ratio`), `Clear Color`, and right-click `Remove Component`.
- **`+ Add Component`**: Adds `RigidBody2D`, `Sphere Collider`, `Box Collider`, `Sprite Renderer`, `Audio Source`, or `Camera`.

### Asset Picker Modal (`AssetPickerModal`)
Opened when clicking a Texture or Audio slot in the Entity Inspector:
- Search input with `X` clear button and **Grid View / List View** toggle.
- `[None] Clear` option to unassign an asset.
- **Import from Disk...**: Opens the native OS file picker, copies external files into the active project's `Assets/` folder if outside it, registers the asset with `AssetManager`, and assigns it immediately.

### Content Browser (`ContentBrowserPanel`)
- **Split View**: Folder tree on the left, sorted thumbnail grid on the right (`.meta`, `.elymeta`, and `assets.meta` files are hidden).
- **Navigation Toolbar**: Back (`<`), Forward (`>`), Up (`^`), `Refresh`, `Path:` breadcrumbs, `Search...` filter, and thumbnail size slider (`48`–`128 px`).
- **Filesystem Watcher**: Polls `Assets/` every `1.5 s` for external changes.
- **Drag-and-Drop**: Drag textures or audio files directly onto `Entity Inspector` slots (`CONTENT_BROWSER_ITEM_TEXTURE`, `CONTENT_BROWSER_ITEM_AUDIO`).
- **Sprite Editor Launch**: Double-click a texture (or right-click -> **Open in Sprite Editor**) to open it in `SpriteEditorPanel`.

### Console (`ConsolePanel`) & Stats (`StatsPanel`)
- **Console**: `spdlog` memory ring buffer (`EditorLogSink`) with `Clear`, text `Filter`, `Trace`/`Info`/`Warn`/`Error` checkboxes, and `Auto-scroll`.
- **Stats & Profiler**: Rolling FPS graph, `Update` / `Physics` / `Render` frame timing breakdown, active entity count, draw calls, primitives, viewport size, debug visualization checkboxes, and `Pixels Per Meter` slider (`10`–`150`).

---

## 4. Keyboard & Mouse Shortcuts

### Global Workspace Shortcuts (`EditorHotkeys.hpp` & `EditorLayer.cpp`)
> Global shortcuts are suppressed while typing in any text input (`io.WantTextInput`) or while the **Sprite Editor** window is open and focused.

| Shortcut | Action | Notes |
|---|---|---|
| `G` | **Move (Translate)** Gizmo | Blender-style Grab (`GizmoOperation::Translate`). |
| `R` | **Rotate** Gizmo | Circular rotation ring (`GizmoOperation::Rotate`). |
| `S` | **Scale** Gizmo | Active when `Ctrl` is not held (`GizmoOperation::Scale`). |
| `W` | Toggle **World / Local** Gizmo Space | Switches `GizmoMode::World` ↔ `GizmoMode::Local`. |
| `E` | Toggle **Snapping** (and Grid) | Toggles `SnapEnabled` and `ShowGrid` together. |
| `Hold Ctrl` *(while dragging gizmo)* | **Temporary Snap** | Applies snap steps during the current gizmo drag. |
| `F` | **Focus Camera** on Selected Entity | Centers `EditorCamera` on the selected entity's position. |
| `Delete` | **Delete Selected Entity** | Edit Mode only; recorded in `CommandHistory`. |
| `Space` | **Play / Pause** Simulation | Toggles between `Play` and `Pause`. |
| `Ctrl + Z` | **Undo** | Edit Mode only (`CommandHistory::Undo`). |
| `Ctrl + Y` or `Ctrl + Shift + Z` | **Redo** | Edit Mode only (`CommandHistory::Redo`). |
| `Ctrl + N` | **New Scene** | Edit Mode only; clears scene and history. |

*(Menu bar items also display accelerator hints `Ctrl+Shift+N`, `Ctrl+Shift+O`, `Ctrl+O`, `Ctrl+S`, `Ctrl+Shift+S`, `Ctrl+Right`, and `Alt+F4`; these are currently menu labels rather than global `OnKeyPressed` bindings.)*

### Scene Viewport Mouse Controls
| Input | Action | Condition |
|---|---|---|
| **Left Click** | Select entity / clear selection | Edit Mode or Play Mode; suppressed over HUD or gizmo handles. |
| **Left Drag** *(on gizmo)* | Translate / Rotate / Scale entity | Edit Mode; commits a single `TransformCommand` on release. |
| **Right Drag** or **Middle Drag** | Pan `EditorCamera` | Edit Mode, cursor hovered over viewport, not dragging gizmo. |
| **Mouse Wheel** | Zoom `EditorCamera` (`5%`–`2000%`) | Edit Mode, cursor hovered over viewport, not dragging gizmo. |

### Sprite Editor Controls (`SpriteEditorPanel`)
| Input | Action | Condition |
|---|---|---|
| **Mouse Wheel** | Zoom toward cursor (`25%`–`3200%`) | Cursor hovered over Sprite Editor canvas. |
| **Middle Drag** or `Space + Left Drag` | Pan canvas view | Cursor hovered over Sprite Editor canvas. |
| **Left Drag** *(empty canvas)* | Create new `SpriteRegion` | Not holding `Space`. |
| **Left Click / Drag** *(inside region)* | Select and move `SpriteRegion` | Clamped to texture bounds. |
| **Left Drag** *(8 white corner/edge handles)* | Resize selected `SpriteRegion` | Clamped to texture bounds (`>= 1x1 px`). |
| **Left Drag** *(cyan pivot crosshair)* | Move normalized `Pivot` (`0.0–1.0`) | Inside selected `SpriteRegion`. |
| **Arrow Keys** | Nudge selected region by `1 px` | Sprite Editor focused, no text input or popup open. |
| `Shift + Arrow Keys` | Resize selected region by `1 px` | Sprite Editor focused, no text input or popup open. |
| `Delete` | Remove selected `SpriteRegion` | Sprite Editor focused, no text input or popup open. |
