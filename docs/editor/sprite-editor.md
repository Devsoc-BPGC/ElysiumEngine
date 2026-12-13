# Sprite Editor & `.elymeta` Workflow

Elysium Engine includes an interactive **Sprite Editor** (`SpriteEditorPanel`) and a non-destructive sidecar metadata format (`.elymeta`) for managing texture filtering, sprite-sheet sub-regions, normalized pivot anchors, and 9-slice border guides without modifying source image files.

---

## 1. Non-Destructive `.elymeta` Sidecar Files

Every texture asset in a project's `Assets/` directory can have an accompanying `.elymeta` file placed directly beside it:

```text
Assets/Textures/
├── player_sheet.png
└── player_sheet.png.elymeta
```

`TextureMetadataSerializer::GetMetaPath()` constructs the sidecar path by appending `.elymeta` to the texture filename (`<texturePath>.elymeta`). `.elymeta` files are automatically hidden from the **Content Browser** grid and ignored during `AssetManager::ScanAssetDirectory()`.

### `.elymeta` Schema
Serialized by `TextureMetadataSerializer` ([`engine/core/src/TextureMetadata.cpp`](../../engine/core/src/TextureMetadata.cpp)):

```yaml
# Elysium Engine Texture Metadata
# Version: 1.0
TextureHandle: 10472918472910472811
FilterSmooth: false
Regions:
  - Name: "player_sheet_0"
    Rect: [0, 0, 32, 32]
    Pivot: [0.5, 0.5]
    Border: [4, 4, 4, 4]
  - Name: "player_sheet_1"
    Rect: [32, 0, 32, 32]
    Pivot: [0.5, 1.0]
    Border: [0, 0, 0, 0]
```

| Field | Type | Description |
|---|---|---|
| `TextureHandle` | `uint64_t` (`AssetHandle`) | Persistent 64-bit UUID linking the sidecar to its texture asset across sessions. |
| `FilterSmooth` | `bool` | `false` = Point / nearest-neighbor (pixel-art crisp); `true` = Bilinear smooth filtering (`sf::Texture::setSmooth`). |
| `Regions[].Name` | `string` | Unique region name within the texture. |
| `Regions[].Rect` | `[x, y, width, height]` (`int`) | Pixel rectangle (`sf::IntRect`) inside the source texture. |
| `Regions[].Pivot` | `[x, y]` (`float`) | Normalized origin in `[0.0, 1.0]` (`[0.0, 0.0]` = Top-Left, `[0.5, 0.5]` = Center, `[0.5, 1.0]` = Bottom-Center). |
| `Regions[].Border` | `[left, right, top, bottom]` (`int`) | 9-slice margin insets in pixels (`sf::Vector4i`). |

> **Runtime Note on 9-Slice Borders**: `Border` values are edited, previewed with green dashed guides in the Sprite Editor, and persisted to `.elymeta`. Runtime `SimpleRenderer` currently renders `SpriteRegion`s using `Rect` and `Pivot` (`sf::Sprite::setTextureRect`), while stretched 9-slice quad rendering is not yet implemented in `SimpleRenderer`.

---

## 2. Opening the Sprite Editor

You can open any project texture in `SpriteEditorPanel` in three ways:
1. **Content Browser (Double-Click)**: Double-click a texture tile (`.png`, `.jpg`, `.jpeg`, `.tga`, `.bmp`).
2. **Content Browser (Context Menu)**: Right-click a texture tile and choose **Open in Sprite Editor**.
3. **Entity Inspector**: Select an entity with a `SpriteRenderer`, assign a texture, and click **Sprite Editor...** next to the Texture Slot.

---

## 3. Manual Region Creation, Editing & Pivots

### Canvas Navigation
- **Zoom**: Scroll the **Mouse Wheel** (`25%` to `3200%`), centered on the cursor. At `>= 600%` (`6x`) zoom, a subtle per-pixel grid overlays the texture. When zoomed above `100%`, the canvas preview enforces nearest-neighbor filtering so individual texels remain sharp regardless of `FilterSmooth`.
- **Pan**: Drag with the **Middle Mouse Button**, or hold **`Space` + Left Drag**.
- **Toolbar Fit / Reset**: Click **Fit to Window** to frame the entire texture, or **Reset View** to return to `100%` zoom centered on the texture.

### Working with `SpriteRegion`s
- **Draw a New Region**: Left-click and drag across empty canvas space. Dimensions (`W x H`) appear above the dashed green marquee; releasing creates a uniquely named `SpriteRegion` (`<TextureStem>_<N>`).
- **Add / Remove from Sidebar**: Use **+ Add Region** (creates a `32x32` region clamped to texture size) or **- Remove** (or press `Delete` while the canvas is focused).
- **Select & Move**: Click a region on the canvas or in the sidebar list, then drag its interior or use **Arrow Keys** to nudge by `1 px`.
- **Resize**: Drag any of the **8 white corner/edge handles**, edit `Position (X, Y)` / `Size (W, H)` in the sidebar, or press **`Shift` + Arrow Keys** to resize by `1 px`. All coordinates are clamped within texture bounds.
- **Rename**: Edit **Name** in the sidebar; empty or duplicate names show a validation warning and are rejected.

### Setting Normalized Pivot Points
Each `SpriteRegion` stores a normalized `Pivot` (`[0.0, 1.0]`):
- **Direct Canvas Drag**: Drag the **cyan crosshair circle** inside the selected region.
- **Numeric Input**: Drag `Pivot (X, Y)` in the sidebar (`0.00` to `1.00`).
- **Pivot Anchor Presets**: Pick from the 9 standard anchors (`Top Left`, `Top Center`, `Top Right`, `Middle Left`, `Center`, `Middle Right`, `Bottom Left`, `Bottom Center`, `Bottom Right`).

### Setting 9-Slice Borders
Under **9-Slice Border (px)** in the sidebar, adjust:
- **Left / Right** (`Border.x`, `Border.y`)
- **Top / Bottom** (`Border.z`, `Border.w`)

Non-zero borders render as green dashed guide lines inside the selected region on the canvas.

---

## 4. Grid Slicing (`Slice` Popup)

For uniform sprite sheets or tilemaps, click **Slice** in the Sprite Editor toolbar to open the **Grid Slicing** popup. While the popup is open, a live cyan grid preview overlays the canvas.

| Setting | Description |
|---|---|
| **Type** | `Grid By Cell Size` (fixed pixel width/height per cell) or `Grid By Cell Count` (divide texture into `Columns` × `Rows`). |
| **Cell Size (W, H)** | Visible in `Grid By Cell Size` mode (default `32 x 32`). |
| **Columns / Rows** | Visible in `Grid By Cell Count` mode. |
| **Offset (X, Y)** | Top-left pixel margin before the grid begins. |
| **Padding (X, Y)** | Pixel spacing between adjacent cells. |
| **Pivot Preset** | Default normalized pivot applied to every generated `SpriteRegion`. |
| **Skip Empty Cells (Alpha == 0)** | Inspects pixel alpha in `m_SourceImage` and skips cells where every pixel is fully transparent. |
| **Keep Existing Regions** | Appends newly sliced regions instead of replacing existing regions (ensuring unique names). |

Click **Slice** to generate the regions into your working metadata.

---

## 5. Applying Changes & Unsaved Guard

Edits made in the Sprite Editor stay in working memory (`Unsaved *` indicator in the toolbar and window title) until you commit or discard them:
- **Apply**: Saves `TextureMetadata` to `<texture>.elymeta` via `AssetManager::SaveTextureMetadata()`, updates `sf::Texture::setSmooth(FilterSmooth)`, and refreshes live `SpriteRenderer` components in both the edit `Scene` and `runtimeScene`.
- **Revert**: Discards uncommitted edits and reloads metadata from `AssetManager`.
- **Unsaved Changes Modal**: Closing the Sprite Editor or opening a different texture while dirty prompts you to **Save**, **Discard**, or **Cancel**.

---

## 6. Assigning Regions on `SpriteRenderer`

Once a texture has regions saved in `.elymeta`:
1. Select an entity in **Scene Hierarchy** or **Scene Viewport**.
2. In **Entity Inspector -> Sprite Renderer**, assign the texture via **Texture Slot** (Asset Picker or drag-and-drop from Content Browser).
3. Use the **Sprite Region** dropdown to pick **Full Texture** or any named `SpriteRegion` (displayed with a cropped thumbnail preview and Rect/Pivot/Border tooltip).
4. Toggle **Use Region Pivot**:
   - **Checked (default)**: `SimpleRenderer` uses the selected `SpriteRegion::Pivot` for both rendering origin and viewport mouse picking (`IsPointInEntity`).
   - **Unchecked**: Uses the component's own `Transform Offsets -> Pivot Anchor` (`SpriteRenderer::Pivot`) instead.
5. Toggle **Smooth Filtering** to update `FilterSmooth` in `.elymeta` immediately.

*(All texture and region assignments in the Inspector integrate with `CommandHistory` for `Ctrl+Z` / `Ctrl+Y` Undo/Redo.)*
