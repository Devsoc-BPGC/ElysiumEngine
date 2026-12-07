#include "elypch.hpp"
#include "SpriteEditorPanel.hpp"
#include "SpriteRenderer.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace Elysium {

namespace {

constexpr float kMinZoom = 0.25f;
constexpr float kMaxZoom = 32.0f;
constexpr float kHandleHalfSize = 4.0f;
constexpr float kHandleHitRadius = 7.0f;
constexpr float kPivotHitRadius = 8.0f;

ImTextureID ToImTextureID(const sf::Texture &tex) {
  ImTextureID textureID{};
  unsigned int nativeHandle = tex.getNativeHandle();
  std::memcpy(&textureID, &nativeHandle, sizeof(nativeHandle));
  return textureID;
}

void DrawDashedLine(ImDrawList *drawList, const ImVec2 &a, const ImVec2 &b,
                    ImU32 color, float thickness = 1.0f,
                    float dashLen = 5.0f, float gapLen = 4.0f) {
  float dx = b.x - a.x;
  float dy = b.y - a.y;
  float len = std::sqrt(dx * dx + dy * dy);
  if (len <= 0.5f) {
    return;
  }

  float ux = dx / len;
  float uy = dy / len;
  float dist = 0.0f;
  while (dist < len) {
    float segEnd = std::min(dist + dashLen, len);
    drawList->AddLine(ImVec2(a.x + ux * dist, a.y + uy * dist),
                      ImVec2(a.x + ux * segEnd, a.y + uy * segEnd),
                      color, thickness);
    dist += dashLen + gapLen;
  }
}

void DrawDashedRect(ImDrawList *drawList, const ImVec2 &pMin, const ImVec2 &pMax,
                    ImU32 color, float thickness = 1.5f) {
  DrawDashedLine(drawList, ImVec2(pMin.x, pMin.y), ImVec2(pMax.x, pMin.y), color, thickness);
  DrawDashedLine(drawList, ImVec2(pMax.x, pMin.y), ImVec2(pMax.x, pMax.y), color, thickness);
  DrawDashedLine(drawList, ImVec2(pMax.x, pMax.y), ImVec2(pMin.x, pMax.y), color, thickness);
  DrawDashedLine(drawList, ImVec2(pMin.x, pMax.y), ImVec2(pMin.x, pMin.y), color, thickness);
}

bool IsRegionTransparent(const sf::Image &img, const sf::IntRect &rect) {
  sf::Vector2u sz = img.getSize();
  if (sz.x == 0 || sz.y == 0 || rect.size.x <= 0 || rect.size.y <= 0) {
    return true;
  }
  unsigned int x0 = static_cast<unsigned int>(std::max(0, rect.position.x));
  unsigned int y0 = static_cast<unsigned int>(std::max(0, rect.position.y));
  unsigned int x1 = std::min(sz.x, static_cast<unsigned int>(rect.position.x + rect.size.x));
  unsigned int y1 = std::min(sz.y, static_cast<unsigned int>(rect.position.y + rect.size.y));

  for (unsigned int y = y0; y < y1; ++y) {
    for (unsigned int x = x0; x < x1; ++x) {
      if (img.getPixel({x, y}).a > 0) {
        return false;
      }
    }
  }
  return true;
}

struct PivotPreset {
  const char *label;
  sf::Vector2f pivot;
};

constexpr std::array<PivotPreset, 9> kPivotPresets = {{
    {"Top Left",      {0.0f, 0.0f}},
    {"Top Center",    {0.5f, 0.0f}},
    {"Top Right",     {1.0f, 0.0f}},
    {"Middle Left",   {0.0f, 0.5f}},
    {"Center",        {0.5f, 0.5f}},
    {"Middle Right",  {1.0f, 0.5f}},
    {"Bottom Left",   {0.0f, 1.0f}},
    {"Bottom Center", {0.5f, 1.0f}},
    {"Bottom Right",  {1.0f, 1.0f}}
}};

int FindMatchingPivotPreset(const sf::Vector2f &pivot) {
  for (size_t i = 0; i < kPivotPresets.size(); ++i) {
    if (std::abs(pivot.x - kPivotPresets[i].pivot.x) < 0.005f &&
        std::abs(pivot.y - kPivotPresets[i].pivot.y) < 0.005f) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

} // namespace

SpriteEditorPanel::SpriteEditorPanel() : EditorPanel("Sprite Editor") {
  isOpen = false;
}

void SpriteEditorPanel::Open(AssetHandle textureHandle) {
  if (static_cast<uint64_t>(textureHandle) == 0) {
    return;
  }

  if (isOpen && m_IsDirty && m_TargetHandle != 0 && m_TargetHandle != textureHandle) {
    m_PendingOpenHandle = textureHandle;
    m_CloseAfterUnsaved = false;
    m_ShowUnsavedModal = true;
    return;
  }

  isOpen = true;
  if (m_TargetHandle != textureHandle) {
    LoadTargetTexture(textureHandle);
  }
}

void SpriteEditorPanel::RequestClose() {
  if (m_IsDirty) {
    m_PendingOpenHandle = 0;
    m_CloseAfterUnsaved = true;
    m_ShowUnsavedModal = true;
  } else {
    isOpen = false;
  }
}

void SpriteEditorPanel::ClearTarget() {
  isOpen = false;
  m_TargetHandle = 0;
  m_PendingOpenHandle = 0;
  m_TargetName.clear();
  m_TargetPath.clear();
  m_ManagedTexture.reset();
  m_CanvasTexture.reset();
  m_HasSourceImage = false;
  m_TextureSize = {0, 0};
  m_WorkingMetadata = TextureMetadata{};
  m_SelectedRegionIndex = -1;
  m_IsDirty = false;
  m_IsFocused = false;
  m_ShowUnsavedModal = false;
  m_CloseAfterUnsaved = false;
  m_DragMode = DragMode::None;
}

void SpriteEditorPanel::LoadTargetTexture(AssetHandle textureHandle) {
  m_TargetHandle = textureHandle;
  m_PendingOpenHandle = 0;
  m_IsDirty = false;
  m_SelectedRegionIndex = -1;
  m_DuplicateNameError = false;
  m_DragMode = DragMode::None;
  m_RegionSearchBuffer[0] = '\0';
  m_NameEditBuffer[0] = '\0';

  const AssetMetadata &assetMeta = AssetManager::Get().GetMetadata(textureHandle);
  m_TargetPath = assetMeta.filePath;
  m_TargetName = assetMeta.filePath.stem().string();
  if (m_TargetName.empty()) {
    m_TargetName = "Sprite";
  }

  m_WorkingMetadata = AssetManager::Get().GetTextureMetadata(textureHandle);
  m_WorkingMetadata.TextureHandle = textureHandle;

  m_ManagedTexture = AssetManager::Get().Load<sf::Texture>(textureHandle);
  if (m_ManagedTexture) {
    m_TextureSize = m_ManagedTexture->getSize();
    m_CanvasTexture = std::make_unique<sf::Texture>(*m_ManagedTexture);
    m_CanvasTexture->setSmooth(false);
    m_SourceImage = m_ManagedTexture->copyToImage();
    m_HasSourceImage = (m_SourceImage.getSize().x > 0 && m_SourceImage.getSize().y > 0);
  } else {
    m_TextureSize = {0, 0};
    m_CanvasTexture.reset();
    m_HasSourceImage = false;
  }

  if (!m_WorkingMetadata.Regions.empty()) {
    m_SelectedRegionIndex = 0;
    SyncNameBufferFromSelection();
  }

  m_FitRequested = true;
}

bool SpriteEditorPanel::ApplyChanges(Scene *scene, Scene *runtimeScene) {
  if (static_cast<uint64_t>(m_TargetHandle) == 0) {
    return false;
  }

  m_WorkingMetadata.TextureHandle = m_TargetHandle;
  if (!AssetManager::Get().SaveTextureMetadata(m_TargetHandle, m_WorkingMetadata)) {
    ELYSIUM_ERROR("SpriteEditor: Failed to save .elymeta for handle {}",
                  static_cast<uint64_t>(m_TargetHandle));
    return false;
  }

  // Refresh live scene sprites referencing this texture so FilterSmooth & regions update immediately
  std::shared_ptr<sf::Texture> refreshedTex = AssetManager::Get().Load<sf::Texture>(m_TargetHandle);
  auto syncSceneSprites = [&](Scene *targetScene) {
    if (!targetScene || !refreshedTex) {
      return;
    }
    for (auto &obj : targetScene->objects) {
      if (!obj) {
        continue;
      }
      if (auto *sprite = obj->GetComponent<SpriteRenderer>()) {
        if (sprite->textureHandle == static_cast<uint64_t>(m_TargetHandle)) {
          sprite->texture = std::make_shared<const Texture>(*refreshedTex);
          sprite->isTextured = true;
        }
      }
    }
  };

  syncSceneSprites(scene);
  syncSceneSprites(runtimeScene);

  m_IsDirty = false;
  ELYSIUM_INFO("SpriteEditor: Applied metadata for '{}' ({} regions)",
               m_TargetPath.generic_string(), m_WorkingMetadata.Regions.size());
  return true;
}

void SpriteEditorPanel::RevertChanges() {
  if (static_cast<uint64_t>(m_TargetHandle) == 0) {
    return;
  }

  m_WorkingMetadata = AssetManager::Get().GetTextureMetadata(m_TargetHandle);
  m_WorkingMetadata.TextureHandle = m_TargetHandle;
  m_IsDirty = false;
  m_DuplicateNameError = false;
  if (m_SelectedRegionIndex >= static_cast<int>(m_WorkingMetadata.Regions.size())) {
    m_SelectedRegionIndex = m_WorkingMetadata.Regions.empty() ? -1 : 0;
  }
  SyncNameBufferFromSelection();
}

std::vector<sf::IntRect> SpriteEditorPanel::ComputeGridSliceRects(sf::Vector2u textureSize,
                                                                  const SliceConfig &config) {
  std::vector<sf::IntRect> rects;
  const int texW = static_cast<int>(textureSize.x);
  const int texH = static_cast<int>(textureSize.y);
  if (texW <= 0 || texH <= 0) {
    return rects;
  }

  const int offX = std::max(0, config.offset.x);
  const int offY = std::max(0, config.offset.y);
  const int padX = std::max(0, config.padding.x);
  const int padY = std::max(0, config.padding.y);

  if (config.mode == SliceMode::GridByCellSize) {
    const int cellW = std::max(1, config.cellSize.x);
    const int cellH = std::max(1, config.cellSize.y);
    const int stepX = cellW + padX;
    const int stepY = cellH + padY;

    for (int y = offY; y + cellH <= texH; y += stepY) {
      for (int x = offX; x + cellW <= texW; x += stepX) {
        rects.emplace_back(sf::Vector2i{x, y}, sf::Vector2i{cellW, cellH});
      }
    }
  } else {
    const int cols = std::max(1, config.cellCount.x);
    const int rows = std::max(1, config.cellCount.y);
    const int availW = texW - offX - (cols - 1) * padX;
    const int availH = texH - offY - (rows - 1) * padY;
    if (availW <= 0 || availH <= 0) {
      return rects;
    }

    const int cellW = availW / cols;
    const int cellH = availH / rows;
    if (cellW <= 0 || cellH <= 0) {
      return rects;
    }

    for (int r = 0; r < rows; ++r) {
      const int y = offY + r * (cellH + padY);
      for (int c = 0; c < cols; ++c) {
        const int x = offX + c * (cellW + padX);
        rects.emplace_back(sf::Vector2i{x, y}, sf::Vector2i{cellW, cellH});
      }
    }
  }

  return rects;
}

std::vector<SpriteRegion> SpriteEditorPanel::GenerateSlicedRegions(const std::string &baseName,
                                                                   sf::Vector2u textureSize,
                                                                   const SliceConfig &config,
                                                                   const sf::Image *sourceImage) {
  std::vector<sf::IntRect> rects = ComputeGridSliceRects(textureSize, config);
  std::vector<SpriteRegion> regions;
  regions.reserve(rects.size());

  const std::string prefix = baseName.empty() ? "Sprite" : baseName;
  const bool canCheckAlpha = config.skipEmptyCells && sourceImage &&
                             sourceImage->getSize() == textureSize;

  size_t index = 0;
  for (const sf::IntRect &rect : rects) {
    if (canCheckAlpha && IsRegionTransparent(*sourceImage, rect)) {
      continue;
    }
    SpriteRegion region;
    region.Name = prefix + "_" + std::to_string(index++);
    region.Rect = rect;
    region.Pivot = config.defaultPivot;
    region.Border = {0, 0, 0, 0};
    regions.push_back(std::move(region));
  }

  return regions;
}

sf::IntRect SpriteEditorPanel::ClampRectToTexture(const sf::IntRect &rect, sf::Vector2u texSize) {
  const int maxW = std::max(1, static_cast<int>(texSize.x));
  const int maxH = std::max(1, static_cast<int>(texSize.y));

  int x = std::clamp(rect.position.x, 0, maxW - 1);
  int y = std::clamp(rect.position.y, 0, maxH - 1);
  int w = std::clamp(rect.size.x, 1, maxW - x);
  int h = std::clamp(rect.size.y, 1, maxH - y);
  return sf::IntRect({x, y}, {w, h});
}

bool SpriteEditorPanel::IsRegionNameUnique(const std::string &candidateName, int ignoreIndex) const {
  if (candidateName.empty()) {
    return false;
  }
  for (size_t i = 0; i < m_WorkingMetadata.Regions.size(); ++i) {
    if (static_cast<int>(i) == ignoreIndex) {
      continue;
    }
    if (m_WorkingMetadata.Regions[i].Name == candidateName) {
      return false;
    }
  }
  return true;
}

std::string SpriteEditorPanel::GenerateUniqueRegionName(const std::string &basePrefix) const {
  const std::string prefix = basePrefix.empty() ? "Sprite" : basePrefix;
  size_t idx = m_WorkingMetadata.Regions.size();
  while (true) {
    std::string candidate = prefix + "_" + std::to_string(idx);
    if (IsRegionNameUnique(candidate, -1)) {
      return candidate;
    }
    ++idx;
  }
}

void SpriteEditorPanel::SyncNameBufferFromSelection() {
  if (m_SelectedRegionIndex >= 0 &&
      m_SelectedRegionIndex < static_cast<int>(m_WorkingMetadata.Regions.size())) {
    const std::string &regName = m_WorkingMetadata.Regions[static_cast<size_t>(m_SelectedRegionIndex)].Name;
    std::strncpy(m_NameEditBuffer, regName.c_str(), sizeof(m_NameEditBuffer) - 1);
    m_NameEditBuffer[sizeof(m_NameEditBuffer) - 1] = '\0';
  } else {
    m_NameEditBuffer[0] = '\0';
  }
  m_DuplicateNameError = false;
}

void SpriteEditorPanel::FitToWindow(const sf::Vector2f &canvasSize) {
  if (m_TextureSize.x == 0 || m_TextureSize.y == 0) {
    m_Zoom = 1.0f;
    m_ViewCenter = {0.0f, 0.0f};
    return;
  }

  const float texW = static_cast<float>(m_TextureSize.x);
  const float texH = static_cast<float>(m_TextureSize.y);
  const float availW = std::max(32.0f, canvasSize.x - 40.0f);
  const float availH = std::max(32.0f, canvasSize.y - 40.0f);

  m_Zoom = std::clamp(std::min(availW / texW, availH / texH), kMinZoom, kMaxZoom);
  m_ViewCenter = {texW * 0.5f, texH * 0.5f};
}

void SpriteEditorPanel::AddNewDefaultRegion() {
  if (m_TextureSize.x == 0 || m_TextureSize.y == 0) {
    return;
  }

  const int texW = static_cast<int>(m_TextureSize.x);
  const int texH = static_cast<int>(m_TextureSize.y);
  const int defW = std::min(32, texW);
  const int defH = std::min(32, texH);

  SpriteRegion region;
  region.Name = GenerateUniqueRegionName(m_TargetName);
  region.Rect = sf::IntRect({0, 0}, {defW, defH});
  region.Pivot = {0.5f, 0.5f};
  region.Border = {0, 0, 0, 0};

  m_WorkingMetadata.Regions.push_back(std::move(region));
  m_SelectedRegionIndex = static_cast<int>(m_WorkingMetadata.Regions.size()) - 1;
  m_IsDirty = true;
  SyncNameBufferFromSelection();
}

void SpriteEditorPanel::RemoveSelectedRegion() {
  if (m_SelectedRegionIndex < 0 ||
      m_SelectedRegionIndex >= static_cast<int>(m_WorkingMetadata.Regions.size())) {
    return;
  }

  m_WorkingMetadata.Regions.erase(m_WorkingMetadata.Regions.begin() + m_SelectedRegionIndex);
  if (m_WorkingMetadata.Regions.empty()) {
    m_SelectedRegionIndex = -1;
  } else if (m_SelectedRegionIndex >= static_cast<int>(m_WorkingMetadata.Regions.size())) {
    m_SelectedRegionIndex = static_cast<int>(m_WorkingMetadata.Regions.size()) - 1;
  }

  m_IsDirty = true;
  SyncNameBufferFromSelection();
}

void SpriteEditorPanel::OnImGuiRender(EditorContext &context, Scene &scene,
                                      SimpleRenderer &renderer) {
  (void)renderer;

  if (!isOpen) {
    m_IsFocused = false;
    return;
  }

  std::string windowTitle = "Sprite Editor";
  if (!m_TargetPath.empty()) {
    windowTitle += " - " + m_TargetPath.filename().string();
  }
  if (m_IsDirty) {
    windowTitle += " *";
  }
  windowTitle += "###SpriteEditor";

  ImVec2 center = ImGui::GetMainViewport()->GetCenter();
  ImGui::SetNextWindowPos(center, ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(1020.0f, 680.0f), ImGuiCond_FirstUseEver);

  bool windowOpen = true;
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));
  const bool visible = ImGui::Begin(windowTitle.c_str(), &windowOpen,
                                    ImGuiWindowFlags_NoCollapse);
  m_IsFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

  if (!windowOpen) {
    RequestClose();
  }

  if (visible) {
    if (static_cast<uint64_t>(m_TargetHandle) == 0 || !m_ManagedTexture) {
      ImGui::Spacing();
      ImGui::TextDisabled("No texture selected.");
      ImGui::TextWrapped("Click \"Sprite Editor...\" on a SpriteRenderer or open a texture from the Content Browser.");
    } else {
      RenderToolbar(context, scene);
      RenderSlicePopup();
      ImGui::Separator();

      const float sidebarWidth = 310.0f;
      const float availWidth = ImGui::GetContentRegionAvail().x;
      const float canvasWidth = std::max(220.0f, availWidth - sidebarWidth - ImGui::GetStyle().ItemSpacing.x);

      RenderCanvas(context);
      (void)canvasWidth;

      ImGui::SameLine();
      RenderSidebar();
    }

    RenderUnsavedChangesModal(context, scene);
  }

  ImGui::End();
  ImGui::PopStyleVar();
}

void SpriteEditorPanel::RenderToolbar(EditorContext &context, Scene &scene) {
  if (ImGui::Button("Slice")) {
    m_OpenSlicePopup = true;
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Configure and run grid sprite slicing");
  }

  ImGui::SameLine();
  if (ImGui::Button("Fit to Window")) {
    FitToWindow(m_LastCanvasSize);
  }

  ImGui::SameLine();
  if (ImGui::Button("Reset View")) {
    m_Zoom = 1.0f;
    m_ViewCenter = {static_cast<float>(m_TextureSize.x) * 0.5f,
                    static_cast<float>(m_TextureSize.y) * 0.5f};
  }

  ImGui::SameLine();
  ImGui::TextDisabled("%s (%ux%u) | Zoom: %.0f%%",
                      m_TargetPath.filename().string().c_str(),
                      m_TextureSize.x, m_TextureSize.y,
                      static_cast<double>(m_Zoom * 100.0f));

  // Right-aligned Revert / Apply controls
  const float buttonW = 78.0f;
  const float spacing = ImGui::GetStyle().ItemSpacing.x;
  const float rightGroupWidth = buttonW * 2.0f + spacing + (m_IsDirty ? 78.0f : 0.0f);
  const float avail = ImGui::GetContentRegionAvail().x;
  if (avail > rightGroupWidth) {
    ImGui::SameLine(ImGui::GetCursorPosX() + avail - rightGroupWidth);
  } else {
    ImGui::SameLine();
  }

  if (m_IsDirty) {
    ImGui::TextColored(ImVec4(1.0f, 0.80f, 0.30f, 1.0f), "Unsaved *");
    ImGui::SameLine();
  }

  if (!m_IsDirty) {
    ImGui::BeginDisabled();
  }
  if (ImGui::Button("Revert", ImVec2(buttonW, 0.0f))) {
    RevertChanges();
  }
  ImGui::SameLine();

  if (m_IsDirty) {
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.22f, 0.52f, 0.30f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.28f, 0.64f, 0.38f, 1.0f));
  }
  if (ImGui::Button("Apply", ImVec2(buttonW, 0.0f))) {
    ApplyChanges(&scene, context.runtimeScene);
  }
  if (m_IsDirty) {
    ImGui::PopStyleColor(2);
  }
  if (!m_IsDirty) {
    ImGui::EndDisabled();
  }
}

void SpriteEditorPanel::RenderSlicePopup() {
  if (m_OpenSlicePopup) {
    ImGui::OpenPopup("SlicePopup");
    m_OpenSlicePopup = false;
  }

  m_SlicePopupOpen = false;
  if (ImGui::BeginPopup("SlicePopup")) {
    m_SlicePopupOpen = true;
    ImGui::Text("Grid Slicing");
    ImGui::Separator();

    const char *modes[] = {"Grid By Cell Size", "Grid By Cell Count"};
    int modeIdx = static_cast<int>(m_SliceConfig.mode);
    if (ImGui::Combo("Type", &modeIdx, modes, 2)) {
      m_SliceConfig.mode = static_cast<SliceMode>(modeIdx);
    }

    if (m_SliceConfig.mode == SliceMode::GridByCellSize) {
      int cell[2] = {m_SliceConfig.cellSize.x, m_SliceConfig.cellSize.y};
      if (ImGui::DragInt2("Cell Size (W, H)", cell, 1.0f, 1, 4096)) {
        m_SliceConfig.cellSize.x = std::max(1, cell[0]);
        m_SliceConfig.cellSize.y = std::max(1, cell[1]);
      }
    } else {
      int count[2] = {m_SliceConfig.cellCount.x, m_SliceConfig.cellCount.y};
      if (ImGui::DragInt2("Columns / Rows", count, 1.0f, 1, 512)) {
        m_SliceConfig.cellCount.x = std::max(1, count[0]);
        m_SliceConfig.cellCount.y = std::max(1, count[1]);
      }
    }

    int offset[2] = {m_SliceConfig.offset.x, m_SliceConfig.offset.y};
    if (ImGui::DragInt2("Offset (X, Y)", offset, 1.0f, 0, 4096)) {
      m_SliceConfig.offset.x = std::max(0, offset[0]);
      m_SliceConfig.offset.y = std::max(0, offset[1]);
    }

    int padding[2] = {m_SliceConfig.padding.x, m_SliceConfig.padding.y};
    if (ImGui::DragInt2("Padding (X, Y)", padding, 1.0f, 0, 1024)) {
      m_SliceConfig.padding.x = std::max(0, padding[0]);
      m_SliceConfig.padding.y = std::max(0, padding[1]);
    }

    int pivotIdx = FindMatchingPivotPreset(m_SliceConfig.defaultPivot);
    const char *pivotPreview = (pivotIdx >= 0) ? kPivotPresets[static_cast<size_t>(pivotIdx)].label : "Custom";
    if (ImGui::BeginCombo("Pivot Preset", pivotPreview)) {
      for (size_t i = 0; i < kPivotPresets.size(); ++i) {
        const bool isSel = (static_cast<int>(i) == pivotIdx);
        if (ImGui::Selectable(kPivotPresets[i].label, isSel)) {
          m_SliceConfig.defaultPivot = kPivotPresets[i].pivot;
        }
        if (isSel) {
          ImGui::SetItemDefaultFocus();
        }
      }
      ImGui::EndCombo();
    }

    ImGui::Checkbox("Skip Empty Cells (Alpha == 0)", &m_SliceConfig.skipEmptyCells);
    ImGui::Checkbox("Keep Existing Regions", &m_SliceConfig.keepExistingRegions);

    const std::vector<sf::IntRect> previewRects = ComputeGridSliceRects(m_TextureSize, m_SliceConfig);
    ImGui::TextDisabled("Grid Cells: %zu", previewRects.size());

    ImGui::Spacing();
    if (ImGui::Button("Slice", ImVec2(100.0f, 0.0f))) {
      std::vector<SpriteRegion> generated = GenerateSlicedRegions(
          m_TargetName, m_TextureSize, m_SliceConfig,
          m_HasSourceImage ? &m_SourceImage : nullptr);

      if (!m_SliceConfig.keepExistingRegions) {
        m_WorkingMetadata.Regions = std::move(generated);
      } else {
        for (auto &reg : generated) {
          if (!IsRegionNameUnique(reg.Name, -1)) {
            reg.Name = GenerateUniqueRegionName(m_TargetName);
          }
          m_WorkingMetadata.Regions.push_back(std::move(reg));
        }
      }

      m_SelectedRegionIndex = m_WorkingMetadata.Regions.empty() ? -1 : 0;
      m_IsDirty = true;
      SyncNameBufferFromSelection();
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(90.0f, 0.0f))) {
      ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
  }
}

void SpriteEditorPanel::RenderCanvas(EditorContext &context) {
  (void)context;

  const float sidebarWidth = 310.0f;
  const float canvasWidth = std::max(220.0f, ImGui::GetContentRegionAvail().x - sidebarWidth - ImGui::GetStyle().ItemSpacing.x);

  ImGui::BeginChild("SpriteEditorCanvas", ImVec2(canvasWidth, 0.0f), true,
                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

  ImVec2 canvasPos = ImGui::GetCursorScreenPos();
  ImVec2 canvasSize = ImGui::GetContentRegionAvail();
  canvasSize.x = std::max(1.0f, canvasSize.x);
  canvasSize.y = std::max(1.0f, canvasSize.y);
  m_LastCanvasSize = {canvasSize.x, canvasSize.y};

  if (m_FitRequested) {
    FitToWindow(m_LastCanvasSize);
    m_FitRequested = false;
  }

  // Enforce crisp nearest-neighbor filtering when zoomed in (> 1.0x)
  const bool desiredSmooth = (m_Zoom > 1.0f) ? false : m_WorkingMetadata.FilterSmooth;
  if (m_CanvasTexture && m_CanvasTexture->isSmooth() != desiredSmooth) {
    m_CanvasTexture->setSmooth(desiredSmooth);
  }

  ImGui::InvisibleButton("##CanvasInteraction", canvasSize,
                         ImGuiButtonFlags_MouseButtonLeft |
                             ImGuiButtonFlags_MouseButtonMiddle |
                             ImGuiButtonFlags_MouseButtonRight);
  const bool isHovered = ImGui::IsItemHovered();
  const ImVec2 canvasMax(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y);
  const ImVec2 canvasCenter(canvasPos.x + canvasSize.x * 0.5f,
                            canvasPos.y + canvasSize.y * 0.5f);

  auto texToScreen = [&](float tx, float ty) -> ImVec2 {
    return ImVec2(canvasCenter.x + (tx - m_ViewCenter.x) * m_Zoom,
                  canvasCenter.y + (ty - m_ViewCenter.y) * m_Zoom);
  };

  auto screenToTex = [&](float sx, float sy) -> sf::Vector2f {
    return sf::Vector2f(m_ViewCenter.x + (sx - canvasCenter.x) / m_Zoom,
                        m_ViewCenter.y + (sy - canvasCenter.y) / m_Zoom);
  };

  auto clampTexelPoint = [&](const sf::Vector2f &pt) -> sf::Vector2i {
    const int maxW = static_cast<int>(m_TextureSize.x);
    const int maxH = static_cast<int>(m_TextureSize.y);
    return sf::Vector2i(std::clamp(static_cast<int>(std::round(pt.x)), 0, maxW),
                        std::clamp(static_cast<int>(std::round(pt.y)), 0, maxH));
  };

  ImGuiIO &io = ImGui::GetIO();
  const ImVec2 mousePos = io.MousePos;

  // 1. Zoom toward mouse cursor
  if (isHovered && io.MouseWheel != 0.0f) {
    const sf::Vector2f texBefore = screenToTex(mousePos.x, mousePos.y);
    const float zoomFactor = std::pow(1.15f, io.MouseWheel);
    m_Zoom = std::clamp(m_Zoom * zoomFactor, kMinZoom, kMaxZoom);
    m_ViewCenter.x = texBefore.x - (mousePos.x - canvasCenter.x) / m_Zoom;
    m_ViewCenter.y = texBefore.y - (mousePos.y - canvasCenter.y) / m_Zoom;
  }

  // 2. Panning (Middle-mouse or Space + Left-drag)
  const bool spaceHeld = ImGui::IsKeyDown(ImGuiKey_Space);
  if (isHovered && (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) ||
                    (spaceHeld && ImGui::IsMouseClicked(ImGuiMouseButton_Left)))) {
    m_DragMode = DragMode::Pan;
  }

  if (m_DragMode == DragMode::Pan) {
    if (ImGui::IsMouseDown(ImGuiMouseButton_Middle) ||
        (spaceHeld && ImGui::IsMouseDown(ImGuiMouseButton_Left))) {
      m_ViewCenter.x -= io.MouseDelta.x / m_Zoom;
      m_ViewCenter.y -= io.MouseDelta.y / m_Zoom;
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    } else {
      m_DragMode = DragMode::None;
    }
  }

  // Helper to compute 8 handle positions for a region in screen space
  auto getHandlePositions = [&](const sf::IntRect &r) -> std::array<ImVec2, 8> {
    const float x0 = static_cast<float>(r.position.x);
    const float y0 = static_cast<float>(r.position.y);
    const float x1 = static_cast<float>(r.position.x + r.size.x);
    const float y1 = static_cast<float>(r.position.y + r.size.y);
    const float xm = (x0 + x1) * 0.5f;
    const float ym = (y0 + y1) * 0.5f;
    return {{
        texToScreen(x0, y0), // TopLeft
        texToScreen(xm, y0), // Top
        texToScreen(x1, y0), // TopRight
        texToScreen(x1, ym), // Right
        texToScreen(x1, y1), // BottomRight
        texToScreen(xm, y1), // Bottom
        texToScreen(x0, y1), // BottomLeft
        texToScreen(x0, ym)  // Left
    }};
  };

  auto setCursorForHandle = [](ResizeHandle h) {
    switch (h) {
    case ResizeHandle::TopLeft:
    case ResizeHandle::BottomRight:
      ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
      break;
    case ResizeHandle::TopRight:
    case ResizeHandle::BottomLeft:
      ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNESW);
      break;
    case ResizeHandle::Top:
    case ResizeHandle::Bottom:
      ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
      break;
    case ResizeHandle::Left:
    case ResizeHandle::Right:
      ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
      break;
    default:
      break;
    }
  };

  auto hitTestSelectedHandles = [&](const SpriteRegion &reg) -> ResizeHandle {
    const auto handles = getHandlePositions(reg.Rect);
    for (size_t i = 0; i < handles.size(); ++i) {
      if (std::abs(mousePos.x - handles[i].x) <= kHandleHitRadius &&
          std::abs(mousePos.y - handles[i].y) <= kHandleHitRadius) {
        return static_cast<ResizeHandle>(i);
      }
    }
    return ResizeHandle::None;
  };

  auto hitTestPivot = [&](const SpriteRegion &reg) -> bool {
    const float px = static_cast<float>(reg.Rect.position.x) +
                     static_cast<float>(reg.Rect.size.x) * reg.Pivot.x;
    const float py = static_cast<float>(reg.Rect.position.y) +
                     static_cast<float>(reg.Rect.size.y) * reg.Pivot.y;
    const ImVec2 pScreen = texToScreen(px, py);
    const float dx = mousePos.x - pScreen.x;
    const float dy = mousePos.y - pScreen.y;
    return (dx * dx + dy * dy) <= (kPivotHitRadius * kPivotHitRadius);
  };

  auto hitTestRegionInterior = [&](const sf::Vector2f &texPt) -> int {
    // Check currently selected region first so overlapping moves feel sticky
    if (m_SelectedRegionIndex >= 0 &&
        m_SelectedRegionIndex < static_cast<int>(m_WorkingMetadata.Regions.size())) {
      const sf::IntRect &r = m_WorkingMetadata.Regions[static_cast<size_t>(m_SelectedRegionIndex)].Rect;
      if (texPt.x >= static_cast<float>(r.position.x) &&
          texPt.x <= static_cast<float>(r.position.x + r.size.x) &&
          texPt.y >= static_cast<float>(r.position.y) &&
          texPt.y <= static_cast<float>(r.position.y + r.size.y)) {
        return m_SelectedRegionIndex;
      }
    }
    for (int i = static_cast<int>(m_WorkingMetadata.Regions.size()) - 1; i >= 0; --i) {
      const sf::IntRect &r = m_WorkingMetadata.Regions[static_cast<size_t>(i)].Rect;
      if (texPt.x >= static_cast<float>(r.position.x) &&
          texPt.x <= static_cast<float>(r.position.x + r.size.x) &&
          texPt.y >= static_cast<float>(r.position.y) &&
          texPt.y <= static_cast<float>(r.position.y + r.size.y)) {
        return i;
      }
    }
    return -1;
  };

  // 3. Hover cursor feedback & Left-Mouse interactions
  const sf::Vector2f mouseTex = screenToTex(mousePos.x, mousePos.y);
  if (isHovered && m_DragMode == DragMode::None && !spaceHeld) {
    if (m_SelectedRegionIndex >= 0 &&
        m_SelectedRegionIndex < static_cast<int>(m_WorkingMetadata.Regions.size())) {
      const SpriteRegion &selReg = m_WorkingMetadata.Regions[static_cast<size_t>(m_SelectedRegionIndex)];
      if (hitTestPivot(selReg)) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
      } else if (ResizeHandle hoveredHandle = hitTestSelectedHandles(selReg);
                 hoveredHandle != ResizeHandle::None) {
        setCursorForHandle(hoveredHandle);
      } else if (hitTestRegionInterior(mouseTex) == m_SelectedRegionIndex) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
      }
    }

    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
      bool handled = false;
      if (m_SelectedRegionIndex >= 0 &&
          m_SelectedRegionIndex < static_cast<int>(m_WorkingMetadata.Regions.size())) {
        const SpriteRegion &selReg = m_WorkingMetadata.Regions[static_cast<size_t>(m_SelectedRegionIndex)];
        if (hitTestPivot(selReg)) {
          m_DragMode = DragMode::MovePivot;
          handled = true;
        } else if (ResizeHandle h = hitTestSelectedHandles(selReg);
                   h != ResizeHandle::None) {
          m_DragMode = DragMode::ResizeHandle;
          m_ActiveResizeHandle = h;
          m_DragStartTexel = clampTexelPoint(mouseTex);
          m_DragOriginalRect = selReg.Rect;
          handled = true;
        }
      }

      if (!handled) {
        int hitIdx = hitTestRegionInterior(mouseTex);
        if (hitIdx >= 0) {
          m_SelectedRegionIndex = hitIdx;
          SyncNameBufferFromSelection();
          m_DragMode = DragMode::MoveRegion;
          m_DragStartTexel = clampTexelPoint(mouseTex);
          m_DragOriginalRect = m_WorkingMetadata.Regions[static_cast<size_t>(hitIdx)].Rect;
        } else {
          // Click/drag on empty space starts creating a new region
          m_DragMode = DragMode::CreateRegion;
          m_DragStartTexel = clampTexelPoint(mouseTex);
          m_DragCurrentTexel = m_DragStartTexel;
        }
      }
    }
  }

  // Active dragging updates
  if (m_DragMode != DragMode::None && m_DragMode != DragMode::Pan) {
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      const sf::Vector2i curTexel = clampTexelPoint(mouseTex);
      const int texW = static_cast<int>(m_TextureSize.x);
      const int texH = static_cast<int>(m_TextureSize.y);

      if (m_DragMode == DragMode::CreateRegion) {
        m_DragCurrentTexel = curTexel;
      } else if (m_SelectedRegionIndex >= 0 &&
                 m_SelectedRegionIndex < static_cast<int>(m_WorkingMetadata.Regions.size())) {
        SpriteRegion &selReg = m_WorkingMetadata.Regions[static_cast<size_t>(m_SelectedRegionIndex)];

        if (m_DragMode == DragMode::MovePivot &&
            selReg.Rect.size.x > 0 && selReg.Rect.size.y > 0) {
          float px = (mouseTex.x - static_cast<float>(selReg.Rect.position.x)) /
                     static_cast<float>(selReg.Rect.size.x);
          float py = (mouseTex.y - static_cast<float>(selReg.Rect.position.y)) /
                     static_cast<float>(selReg.Rect.size.y);
          selReg.Pivot.x = std::clamp(px, 0.0f, 1.0f);
          selReg.Pivot.y = std::clamp(py, 0.0f, 1.0f);
          m_IsDirty = true;
          ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        } else if (m_DragMode == DragMode::MoveRegion) {
          const int dx = curTexel.x - m_DragStartTexel.x;
          const int dy = curTexel.y - m_DragStartTexel.y;
          const int newX = std::clamp(m_DragOriginalRect.position.x + dx,
                                      0, std::max(0, texW - m_DragOriginalRect.size.x));
          const int newY = std::clamp(m_DragOriginalRect.position.y + dy,
                                      0, std::max(0, texH - m_DragOriginalRect.size.y));
          if (selReg.Rect.position.x != newX || selReg.Rect.position.y != newY) {
            selReg.Rect.position = {newX, newY};
            m_IsDirty = true;
          }
          ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        } else if (m_DragMode == DragMode::ResizeHandle) {
          const int dx = curTexel.x - m_DragStartTexel.x;
          const int dy = curTexel.y - m_DragStartTexel.y;
          int left = m_DragOriginalRect.position.x;
          int top = m_DragOriginalRect.position.y;
          int right = m_DragOriginalRect.position.x + m_DragOriginalRect.size.x;
          int bottom = m_DragOriginalRect.position.y + m_DragOriginalRect.size.y;

          const bool moveLeft = (m_ActiveResizeHandle == ResizeHandle::TopLeft ||
                                 m_ActiveResizeHandle == ResizeHandle::Left ||
                                 m_ActiveResizeHandle == ResizeHandle::BottomLeft);
          const bool moveRight = (m_ActiveResizeHandle == ResizeHandle::TopRight ||
                                  m_ActiveResizeHandle == ResizeHandle::Right ||
                                  m_ActiveResizeHandle == ResizeHandle::BottomRight);
          const bool moveTop = (m_ActiveResizeHandle == ResizeHandle::TopLeft ||
                                m_ActiveResizeHandle == ResizeHandle::Top ||
                                m_ActiveResizeHandle == ResizeHandle::TopRight);
          const bool moveBottom = (m_ActiveResizeHandle == ResizeHandle::BottomLeft ||
                                   m_ActiveResizeHandle == ResizeHandle::Bottom ||
                                   m_ActiveResizeHandle == ResizeHandle::BottomRight);

          if (moveLeft)   left = std::clamp(left + dx, 0, right - 1);
          if (moveRight)  right = std::clamp(right + dx, left + 1, texW);
          if (moveTop)    top = std::clamp(top + dy, 0, bottom - 1);
          if (moveBottom) bottom = std::clamp(bottom + dy, top + 1, texH);

          sf::IntRect newRect({left, top}, {right - left, bottom - top});
          if (selReg.Rect != newRect) {
            selReg.Rect = newRect;
            m_IsDirty = true;
          }
          setCursorForHandle(m_ActiveResizeHandle);
        }
      }
    } else {
      // Mouse released
      if (m_DragMode == DragMode::CreateRegion) {
        const int minX = std::min(m_DragStartTexel.x, m_DragCurrentTexel.x);
        const int maxX = std::max(m_DragStartTexel.x, m_DragCurrentTexel.x);
        const int minY = std::min(m_DragStartTexel.y, m_DragCurrentTexel.y);
        const int maxY = std::max(m_DragStartTexel.y, m_DragCurrentTexel.y);
        const int w = maxX - minX;
        const int h = maxY - minY;
        if (w >= 1 && h >= 1) {
          SpriteRegion newRegion;
          newRegion.Name = GenerateUniqueRegionName(m_TargetName);
          newRegion.Rect = sf::IntRect({minX, minY}, {w, h});
          newRegion.Pivot = {0.5f, 0.5f};
          newRegion.Border = {0, 0, 0, 0};
          m_WorkingMetadata.Regions.push_back(std::move(newRegion));
          m_SelectedRegionIndex = static_cast<int>(m_WorkingMetadata.Regions.size()) - 1;
          m_IsDirty = true;
          SyncNameBufferFromSelection();
        } else {
          m_SelectedRegionIndex = -1;
          SyncNameBufferFromSelection();
        }
      }
      m_DragMode = DragMode::None;
      m_ActiveResizeHandle = ResizeHandle::None;
    }
  }

  // 4. Keyboard shortcuts for selected region
  HandleCanvasKeyboardShortcuts();

  // 5. Render Canvas Layers
  ImDrawList *drawList = ImGui::GetWindowDrawList();
  drawList->PushClipRect(canvasPos, canvasMax, true);

  // Canvas background
  drawList->AddRectFilled(canvasPos, canvasMax, IM_COL32(34, 36, 40, 255));

  const ImVec2 texMin = texToScreen(0.0f, 0.0f);
  const ImVec2 texMax = texToScreen(static_cast<float>(m_TextureSize.x),
                                    static_cast<float>(m_TextureSize.y));

  // Transparency checkerboard behind texture bounds (only visible portion)
  const float visX0 = std::max(canvasPos.x, texMin.x);
  const float visY0 = std::max(canvasPos.y, texMin.y);
  const float visX1 = std::min(canvasMax.x, texMax.x);
  const float visY1 = std::min(canvasMax.y, texMax.y);
  if (visX1 > visX0 && visY1 > visY0) {
    constexpr float kTileSize = 12.0f;
    const int colStart = static_cast<int>(std::floor((visX0 - texMin.x) / kTileSize));
    const int colEnd = static_cast<int>(std::ceil((visX1 - texMin.x) / kTileSize));
    const int rowStart = static_cast<int>(std::floor((visY0 - texMin.y) / kTileSize));
    const int rowEnd = static_cast<int>(std::ceil((visY1 - texMin.y) / kTileSize));

    for (int row = rowStart; row < rowEnd; ++row) {
      const float y0 = std::max(visY0, texMin.y + static_cast<float>(row) * kTileSize);
      const float y1 = std::min(visY1, texMin.y + static_cast<float>(row + 1) * kTileSize);
      for (int col = colStart; col < colEnd; ++col) {
        const float x0 = std::max(visX0, texMin.x + static_cast<float>(col) * kTileSize);
        const float x1 = std::min(visX1, texMin.x + static_cast<float>(col + 1) * kTileSize);
        const bool isLight = ((row + col) & 1) == 0;
        drawList->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1),
                                isLight ? IM_COL32(96, 98, 104, 255)
                                        : IM_COL32(66, 68, 74, 255));
      }
    }
  }

  // Texture quad
  if (m_CanvasTexture && m_CanvasTexture->getSize().x > 0 && m_CanvasTexture->getSize().y > 0) {
    drawList->AddImage(ToImTextureID(*m_CanvasTexture), texMin, texMax);
  }
  drawList->AddRect(texMin, texMax, IM_COL32(140, 145, 155, 180), 0.0f, 0, 1.0f);

  // Subtle pixel grid when zoomed in >= 6x
  if (m_Zoom >= 6.0f && visX1 > visX0 && visY1 > visY0) {
    const int pxStart = std::max(0, static_cast<int>(std::floor(screenToTex(visX0, visY0).x)));
    const int pxEnd = std::min(static_cast<int>(m_TextureSize.x),
                               static_cast<int>(std::ceil(screenToTex(visX1, visY1).x)));
    const int pyStart = std::max(0, static_cast<int>(std::floor(screenToTex(visX0, visY0).y)));
    const int pyEnd = std::min(static_cast<int>(m_TextureSize.y),
                               static_cast<int>(std::ceil(screenToTex(visX1, visY1).y)));
    constexpr ImU32 kPixelGridCol = IM_COL32(255, 255, 255, 24);
    for (int x = pxStart; x <= pxEnd; ++x) {
      const float sx = texToScreen(static_cast<float>(x), 0.0f).x;
      drawList->AddLine(ImVec2(sx, visY0), ImVec2(sx, visY1), kPixelGridCol, 1.0f);
    }
    for (int y = pyStart; y <= pyEnd; ++y) {
      const float sy = texToScreen(0.0f, static_cast<float>(y)).y;
      drawList->AddLine(ImVec2(visX0, sy), ImVec2(visX1, sy), kPixelGridCol, 1.0f);
    }
  }

  // Live Grid Slice preview while Slice popup is open
  if (m_SlicePopupOpen) {
    const std::vector<sf::IntRect> sliceRects = ComputeGridSliceRects(m_TextureSize, m_SliceConfig);
    for (const sf::IntRect &r : sliceRects) {
      const ImVec2 pMin = texToScreen(static_cast<float>(r.position.x),
                                      static_cast<float>(r.position.y));
      const ImVec2 pMax = texToScreen(static_cast<float>(r.position.x + r.size.x),
                                      static_cast<float>(r.position.y + r.size.y));
      drawList->AddRect(pMin, pMax, IM_COL32(70, 220, 255, 200), 0.0f, 0, 1.2f);
    }
  }

  // Render all SpriteRegions
  for (size_t i = 0; i < m_WorkingMetadata.Regions.size(); ++i) {
    const SpriteRegion &reg = m_WorkingMetadata.Regions[i];
    const bool isSelected = (static_cast<int>(i) == m_SelectedRegionIndex);
    const ImVec2 pMin = texToScreen(static_cast<float>(reg.Rect.position.x),
                                    static_cast<float>(reg.Rect.position.y));
    const ImVec2 pMax = texToScreen(static_cast<float>(reg.Rect.position.x + reg.Rect.size.x),
                                    static_cast<float>(reg.Rect.position.y + reg.Rect.size.y));

    if (isSelected) {
      drawList->AddRectFilled(pMin, pMax, IM_COL32(255, 205, 65, 32));
      drawList->AddRect(pMin, pMax, IM_COL32(255, 210, 65, 255), 0.0f, 0, 2.0f);
    } else {
      drawList->AddRectFilled(pMin, pMax, IM_COL32(80, 175, 255, 24));
      drawList->AddRect(pMin, pMax, IM_COL32(80, 175, 255, 190), 0.0f, 0, 1.0f);
    }

    // Draw 9-slice border guides (green dashed lines) when non-zero
    if (reg.Border.x > 0 || reg.Border.y > 0 || reg.Border.z > 0 || reg.Border.w > 0) {
      constexpr ImU32 kSliceCol = IM_COL32(80, 235, 120, 220);
      const float rx = static_cast<float>(reg.Rect.position.x);
      const float ry = static_cast<float>(reg.Rect.position.y);
      const float rw = static_cast<float>(reg.Rect.size.x);
      const float rh = static_cast<float>(reg.Rect.size.y);

      if (reg.Border.x > 0) {
        const float lx = rx + std::clamp(static_cast<float>(reg.Border.x), 0.0f, rw);
        DrawDashedLine(drawList, texToScreen(lx, ry), texToScreen(lx, ry + rh), kSliceCol, 1.25f);
      }
      if (reg.Border.y > 0) {
        const float rxLine = rx + std::clamp(rw - static_cast<float>(reg.Border.y), 0.0f, rw);
        DrawDashedLine(drawList, texToScreen(rxLine, ry), texToScreen(rxLine, ry + rh), kSliceCol, 1.25f);
      }
      if (reg.Border.z > 0) {
        const float ty = ry + std::clamp(static_cast<float>(reg.Border.z), 0.0f, rh);
        DrawDashedLine(drawList, texToScreen(rx, ty), texToScreen(rx + rw, ty), kSliceCol, 1.25f);
      }
      if (reg.Border.w > 0) {
        const float by = ry + std::clamp(rh - static_cast<float>(reg.Border.w), 0.0f, rh);
        DrawDashedLine(drawList, texToScreen(rx, by), texToScreen(rx + rw, by), kSliceCol, 1.25f);
      }
    }

    // Region name tag if large enough on screen
    if ((pMax.x - pMin.x) >= 34.0f && (pMax.y - pMin.y) >= 18.0f) {
      drawList->AddText(ImVec2(pMin.x + 4.0f, pMin.y + 2.0f),
                        isSelected ? IM_COL32(255, 235, 150, 240)
                                   : IM_COL32(210, 230, 255, 200),
                        reg.Name.c_str());
    }
  }

  // Draw 8 resize handles & pivot gizmo for the selected region on top
  if (m_SelectedRegionIndex >= 0 &&
      m_SelectedRegionIndex < static_cast<int>(m_WorkingMetadata.Regions.size())) {
    const SpriteRegion &selReg = m_WorkingMetadata.Regions[static_cast<size_t>(m_SelectedRegionIndex)];
    const auto handles = getHandlePositions(selReg.Rect);
    for (const ImVec2 &hPos : handles) {
      drawList->AddRectFilled(
          ImVec2(hPos.x - kHandleHalfSize, hPos.y - kHandleHalfSize),
          ImVec2(hPos.x + kHandleHalfSize, hPos.y + kHandleHalfSize),
          IM_COL32(255, 255, 255, 255));
      drawList->AddRect(
          ImVec2(hPos.x - kHandleHalfSize, hPos.y - kHandleHalfSize),
          ImVec2(hPos.x + kHandleHalfSize, hPos.y + kHandleHalfSize),
          IM_COL32(25, 25, 30, 255), 0.0f, 0, 1.5f);
    }

    // Pivot gizmo crosshair + circle
    const float px = static_cast<float>(selReg.Rect.position.x) +
                     static_cast<float>(selReg.Rect.size.x) * selReg.Pivot.x;
    const float py = static_cast<float>(selReg.Rect.position.y) +
                     static_cast<float>(selReg.Rect.size.y) * selReg.Pivot.y;
    const ImVec2 pScreen = texToScreen(px, py);

    drawList->AddCircleFilled(pScreen, 5.0f, IM_COL32(55, 210, 255, 220));
    drawList->AddCircle(pScreen, 5.5f, IM_COL32(15, 20, 25, 255), 0, 1.5f);
    drawList->AddLine(ImVec2(pScreen.x - 9.0f, pScreen.y),
                      ImVec2(pScreen.x + 9.0f, pScreen.y),
                      IM_COL32(55, 210, 255, 240), 1.5f);
    drawList->AddLine(ImVec2(pScreen.x, pScreen.y - 9.0f),
                      ImVec2(pScreen.x, pScreen.y + 9.0f),
                      IM_COL32(55, 210, 255, 240), 1.5f);
  }

  // Live preview rect while dragging a new region
  if (m_DragMode == DragMode::CreateRegion) {
    const int minX = std::min(m_DragStartTexel.x, m_DragCurrentTexel.x);
    const int maxX = std::max(m_DragStartTexel.x, m_DragCurrentTexel.x);
    const int minY = std::min(m_DragStartTexel.y, m_DragCurrentTexel.y);
    const int maxY = std::max(m_DragStartTexel.y, m_DragCurrentTexel.y);
    if (maxX > minX && maxY > minY) {
      const ImVec2 pMin = texToScreen(static_cast<float>(minX), static_cast<float>(minY));
      const ImVec2 pMax = texToScreen(static_cast<float>(maxX), static_cast<float>(maxY));
      drawList->AddRectFilled(pMin, pMax, IM_COL32(100, 240, 160, 40));
      DrawDashedRect(drawList, pMin, pMax, IM_COL32(100, 245, 165, 255), 1.5f);

      char sizeText[48];
      std::snprintf(sizeText, sizeof(sizeText), "%d x %d", maxX - minX, maxY - minY);
      drawList->AddText(ImVec2(pMin.x + 4.0f, pMin.y - 18.0f),
                        IM_COL32(150, 255, 190, 255), sizeText);
    }
  }

  // Bottom-left canvas hint overlay
  if (isHovered) {
    const int hx = std::clamp(static_cast<int>(std::floor(mouseTex.x)), 0,
                              std::max(0, static_cast<int>(m_TextureSize.x) - 1));
    const int hy = std::clamp(static_cast<int>(std::floor(mouseTex.y)), 0,
                              std::max(0, static_cast<int>(m_TextureSize.y) - 1));
    char hintBuf[128];
    std::snprintf(hintBuf, sizeof(hintBuf),
                  "Pixel: (%d, %d)  |  Wheel: Zoom  |  MMB / Space+Drag: Pan  |  Drag Empty: Create Region",
                  hx, hy);
    drawList->AddText(ImVec2(canvasPos.x + 8.0f, canvasMax.y - 22.0f),
                      IM_COL32(210, 215, 225, 200), hintBuf);
  }

  drawList->PopClipRect();
  ImGui::EndChild();
}

void SpriteEditorPanel::HandleCanvasKeyboardShortcuts() {
  if (!m_IsFocused || ImGui::GetIO().WantTextInput ||
      ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
    return;
  }

  if (m_SelectedRegionIndex < 0 ||
      m_SelectedRegionIndex >= static_cast<int>(m_WorkingMetadata.Regions.size())) {
    return;
  }

  if (ImGui::IsKeyPressed(ImGuiKey_Delete)) {
    RemoveSelectedRegion();
    return;
  }

  const bool shift = ImGui::GetIO().KeyShift;
  int dx = 0;
  int dy = 0;
  if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow))  dx = -1;
  if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) dx = 1;
  if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))    dy = -1;
  if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))  dy = 1;

  if (dx == 0 && dy == 0) {
    return;
  }

  SpriteRegion &reg = m_WorkingMetadata.Regions[static_cast<size_t>(m_SelectedRegionIndex)];
  const int texW = std::max(1, static_cast<int>(m_TextureSize.x));
  const int texH = std::max(1, static_cast<int>(m_TextureSize.y));
  sf::IntRect nextRect = reg.Rect;

  if (shift) {
    nextRect.size.x = std::clamp(nextRect.size.x + dx, 1, texW - nextRect.position.x);
    nextRect.size.y = std::clamp(nextRect.size.y + dy, 1, texH - nextRect.position.y);
  } else {
    nextRect.position.x = std::clamp(nextRect.position.x + dx, 0, std::max(0, texW - nextRect.size.x));
    nextRect.position.y = std::clamp(nextRect.position.y + dy, 0, std::max(0, texH - nextRect.size.y));
  }

  if (nextRect != reg.Rect) {
    reg.Rect = nextRect;
    m_IsDirty = true;
  }
}

void SpriteEditorPanel::RenderSidebar() {
  ImGui::BeginChild("SpriteEditorSidebar", ImVec2(0.0f, 0.0f), true);

  // 1. Texture-Level Settings
  ImGui::Text("Texture Settings");
  ImGui::Separator();
  const char *filterModes[] = {"Point (Crisp)", "Bilinear (Smooth)"};
  int filterIdx = m_WorkingMetadata.FilterSmooth ? 1 : 0;
  if (ImGui::Combo("Filter Mode", &filterIdx, filterModes, 2)) {
    const bool newSmooth = (filterIdx == 1);
    if (m_WorkingMetadata.FilterSmooth != newSmooth) {
      m_WorkingMetadata.FilterSmooth = newSmooth;
      m_IsDirty = true;
    }
  }

  ImGui::Spacing();
  ImGui::Separator();

  // 2. Regions List
  ImGui::Text("Sprite Regions (%zu)", m_WorkingMetadata.Regions.size());
  if (ImGui::Button("+ Add Region", ImVec2(138.0f, 0.0f))) {
    AddNewDefaultRegion();
  }
  ImGui::SameLine();
  const bool hasSel = (m_SelectedRegionIndex >= 0 &&
                       m_SelectedRegionIndex < static_cast<int>(m_WorkingMetadata.Regions.size()));
  if (!hasSel) {
    ImGui::BeginDisabled();
  }
  if (ImGui::Button("- Remove", ImVec2(-1.0f, 0.0f))) {
    RemoveSelectedRegion();
  }
  if (!hasSel) {
    ImGui::EndDisabled();
  }

  ImGui::SetNextItemWidth(-1.0f);
  ImGui::InputTextWithHint("##RegionSearch", "Filter regions...",
                           m_RegionSearchBuffer, sizeof(m_RegionSearchBuffer));

  std::string filterLower = m_RegionSearchBuffer;
  std::transform(filterLower.begin(), filterLower.end(), filterLower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

  const float listHeight = 165.0f;
  ImGui::BeginChild("RegionsListChild", ImVec2(0.0f, listHeight), true);
  for (size_t i = 0; i < m_WorkingMetadata.Regions.size(); ++i) {
    const SpriteRegion &reg = m_WorkingMetadata.Regions[i];
    if (!filterLower.empty()) {
      std::string nameLower = reg.Name;
      std::transform(nameLower.begin(), nameLower.end(), nameLower.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      if (nameLower.find(filterLower) == std::string::npos) {
        continue;
      }
    }

    ImGui::PushID(static_cast<int>(i));
    const bool isSelected = (static_cast<int>(i) == m_SelectedRegionIndex);
    char labelBuf[256];
    std::snprintf(labelBuf, sizeof(labelBuf), "%s  (%dx%d)",
                  reg.Name.c_str(), reg.Rect.size.x, reg.Rect.size.y);
    if (ImGui::Selectable(labelBuf, isSelected)) {
      m_SelectedRegionIndex = static_cast<int>(i);
      SyncNameBufferFromSelection();
    }
    ImGui::PopID();
  }
  ImGui::EndChild();

  ImGui::Spacing();
  ImGui::Separator();

  // 3. Selected Region Properties
  ImGui::Text("Selected Region");
  if (m_SelectedRegionIndex >= 0 &&
      m_SelectedRegionIndex < static_cast<int>(m_WorkingMetadata.Regions.size())) {
    SpriteRegion &reg = m_WorkingMetadata.Regions[static_cast<size_t>(m_SelectedRegionIndex)];

    if (ImGui::InputText("Name", m_NameEditBuffer, sizeof(m_NameEditBuffer))) {
      std::string candidate = m_NameEditBuffer;
      if (IsRegionNameUnique(candidate, m_SelectedRegionIndex)) {
        m_DuplicateNameError = false;
        if (reg.Name != candidate) {
          reg.Name = candidate;
          m_IsDirty = true;
        }
      } else {
        m_DuplicateNameError = true;
      }
    }
    if (m_DuplicateNameError) {
      ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f),
                         "Name must be non-empty and unique.");
    }

    const int texW = std::max(1, static_cast<int>(m_TextureSize.x));
    const int texH = std::max(1, static_cast<int>(m_TextureSize.y));

    int pos[2] = {reg.Rect.position.x, reg.Rect.position.y};
    if (ImGui::DragInt2("Position (X, Y)", pos, 1.0f, 0, std::max(texW, texH))) {
      sf::IntRect nextRect({pos[0], pos[1]}, reg.Rect.size);
      nextRect = ClampRectToTexture(nextRect, m_TextureSize);
      if (nextRect != reg.Rect) {
        reg.Rect = nextRect;
        m_IsDirty = true;
      }
    }

    int sz[2] = {reg.Rect.size.x, reg.Rect.size.y};
    if (ImGui::DragInt2("Size (W, H)", sz, 1.0f, 1, std::max(texW, texH))) {
      sf::IntRect nextRect(reg.Rect.position, {std::max(1, sz[0]), std::max(1, sz[1])});
      nextRect = ClampRectToTexture(nextRect, m_TextureSize);
      if (nextRect != reg.Rect) {
        reg.Rect = nextRect;
        m_IsDirty = true;
      }
    }

    float pivot[2] = {reg.Pivot.x, reg.Pivot.y};
    if (ImGui::DragFloat2("Pivot (X, Y)", pivot, 0.01f, 0.0f, 1.0f, "%.2f")) {
      sf::Vector2f clampedPivot(std::clamp(pivot[0], 0.0f, 1.0f),
                                std::clamp(pivot[1], 0.0f, 1.0f));
      if (clampedPivot != reg.Pivot) {
        reg.Pivot = clampedPivot;
        m_IsDirty = true;
      }
    }

    const int pivotPresetIdx = FindMatchingPivotPreset(reg.Pivot);
    const char *presetPreview = (pivotPresetIdx >= 0)
                                    ? kPivotPresets[static_cast<size_t>(pivotPresetIdx)].label
                                    : "Custom";
    if (ImGui::BeginCombo("Pivot Anchor", presetPreview)) {
      for (size_t i = 0; i < kPivotPresets.size(); ++i) {
        const bool isSel = (static_cast<int>(i) == pivotPresetIdx);
        if (ImGui::Selectable(kPivotPresets[i].label, isSel)) {
          if (reg.Pivot != kPivotPresets[i].pivot) {
            reg.Pivot = kPivotPresets[i].pivot;
            m_IsDirty = true;
          }
        }
        if (isSel) {
          ImGui::SetItemDefaultFocus();
        }
      }
      ImGui::EndCombo();
    }

    ImGui::Spacing();
    ImGui::Text("9-Slice Border (px)");
    int borderLR[2] = {reg.Border.x, reg.Border.y};
    if (ImGui::DragInt2("Left / Right", borderLR, 1.0f, 0, reg.Rect.size.x)) {
      reg.Border.x = std::max(0, borderLR[0]);
      reg.Border.y = std::max(0, borderLR[1]);
      m_IsDirty = true;
    }
    int borderTB[2] = {reg.Border.z, reg.Border.w};
    if (ImGui::DragInt2("Top / Bottom", borderTB, 1.0f, 0, reg.Rect.size.y)) {
      reg.Border.z = std::max(0, borderTB[0]);
      reg.Border.w = std::max(0, borderTB[1]);
      m_IsDirty = true;
    }
  } else {
    ImGui::TextDisabled("Select a region or drag on the canvas to create one.");
  }

  ImGui::EndChild();
}

void SpriteEditorPanel::RenderUnsavedChangesModal(EditorContext &context, Scene &scene) {
  if (m_ShowUnsavedModal) {
    ImGui::OpenPopup("Unsaved Sprite Changes");
    m_ShowUnsavedModal = false;
  }

  ImVec2 center = ImGui::GetMainViewport()->GetCenter();
  ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  if (ImGui::BeginPopupModal("Unsaved Sprite Changes", nullptr,
                             ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::Text("Save changes to '%s.elymeta' before %s?",
                m_TargetPath.filename().string().c_str(),
                m_CloseAfterUnsaved ? "closing" : "switching textures");
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    auto completePendingAction = [&]() {
      if (m_CloseAfterUnsaved) {
        isOpen = false;
        m_CloseAfterUnsaved = false;
      } else if (static_cast<uint64_t>(m_PendingOpenHandle) != 0) {
        AssetHandle next = m_PendingOpenHandle;
        m_PendingOpenHandle = 0;
        LoadTargetTexture(next);
      }
      ImGui::CloseCurrentPopup();
    };

    if (ImGui::Button("Save", ImVec2(95.0f, 0.0f))) {
      ApplyChanges(&scene, context.runtimeScene);
      completePendingAction();
    }
    ImGui::SameLine();
    if (ImGui::Button("Discard", ImVec2(95.0f, 0.0f))) {
      m_IsDirty = false;
      completePendingAction();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(95.0f, 0.0f))) {
      m_PendingOpenHandle = 0;
      m_CloseAfterUnsaved = false;
      ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
  }
}

} // namespace Elysium
