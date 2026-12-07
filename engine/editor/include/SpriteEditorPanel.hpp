#pragma once

#include "AssetManager.hpp"
#include "EditorPanel.hpp"
#include "TextureMetadata.hpp"
#include <SFML/Graphics/Image.hpp>
#include <SFML/Graphics/Texture.hpp>
#include <memory>
#include <string>
#include <vector>

namespace Elysium {

/**
 * @brief Interactive Sprite Editor panel for slicing sprite sheets, editing
 * sub-sprite regions, pivot anchors, 9-slice borders, and texture filtering.
 */
class ELYSIUM_API SpriteEditorPanel : public EditorPanel {
public:
  enum class SliceMode {
    GridByCellSize = 0,
    GridByCellCount = 1
  };

  struct SliceConfig {
    SliceMode mode = SliceMode::GridByCellSize;
    sf::Vector2i cellSize{32, 32};
    sf::Vector2i cellCount{1, 1};
    sf::Vector2i offset{0, 0};
    sf::Vector2i padding{0, 0};
    bool skipEmptyCells = true;
    bool keepExistingRegions = false;
    sf::Vector2f defaultPivot{0.5f, 0.5f};
  };

  SpriteEditorPanel();
  ~SpriteEditorPanel() override = default;

  void OnImGuiRender(EditorContext &context, Scene &scene,
                     SimpleRenderer &renderer) override;

  /**
   * @brief Opens the Sprite Editor targeting the given texture AssetHandle.
   * Prompts for unsaved changes if a different dirty texture is currently open.
   */
  void Open(AssetHandle textureHandle);

  /**
   * @brief Requests closing the Sprite Editor (prompts if unsaved changes exist).
   */
  void RequestClose();

  /**
   * @brief Resets panel state (used when unloading/switching projects).
   */
  void ClearTarget();

  /**
   * @brief Persists working TextureMetadata to .elymeta and refreshes live scene sprites.
   */
  bool ApplyChanges(Scene *scene = nullptr, Scene *runtimeScene = nullptr);

  /**
   * @brief Discards working edits and reloads metadata from AssetManager.
   */
  void RevertChanges();

  [[nodiscard]] bool HasUnsavedChanges() const { return m_IsDirty; }
  [[nodiscard]] bool IsFocused() const { return m_IsFocused; }
  [[nodiscard]] AssetHandle GetTargetHandle() const { return m_TargetHandle; }
  [[nodiscard]] const TextureMetadata &GetWorkingMetadata() const { return m_WorkingMetadata; }

  /**
   * @brief Computes deterministic grid rectangles within texture bounds.
   */
  static std::vector<sf::IntRect> ComputeGridSliceRects(sf::Vector2u textureSize,
                                                        const SliceConfig &config);

  /**
   * @brief Generates named SpriteRegion entries from a SliceConfig, optionally
   * skipping cells whose pixels are completely transparent (alpha == 0).
   */
  static std::vector<SpriteRegion> GenerateSlicedRegions(const std::string &baseName,
                                                         sf::Vector2u textureSize,
                                                         const SliceConfig &config,
                                                         const sf::Image *sourceImage = nullptr);

private:
  enum class DragMode {
    None,
    Pan,
    CreateRegion,
    MoveRegion,
    ResizeHandle,
    MovePivot
  };

  enum class ResizeHandle {
    None = -1,
    TopLeft = 0,
    Top,
    TopRight,
    Right,
    BottomRight,
    Bottom,
    BottomLeft,
    Left
  };

  void LoadTargetTexture(AssetHandle textureHandle);
  void RenderToolbar(EditorContext &context, Scene &scene);
  void RenderSlicePopup();
  void RenderCanvas(EditorContext &context);
  void RenderSidebar();
  void RenderUnsavedChangesModal(EditorContext &context, Scene &scene);

  void HandleCanvasKeyboardShortcuts();
  void FitToWindow(const sf::Vector2f &canvasSize);
  void AddNewDefaultRegion();
  void RemoveSelectedRegion();
  std::string GenerateUniqueRegionName(const std::string &basePrefix) const;
  bool IsRegionNameUnique(const std::string &candidateName, int ignoreIndex) const;
  void SyncNameBufferFromSelection();

  static sf::IntRect ClampRectToTexture(const sf::IntRect &rect, sf::Vector2u texSize);

private:
  AssetHandle m_TargetHandle = 0;
  AssetHandle m_PendingOpenHandle = 0;
  std::string m_TargetName;
  std::filesystem::path m_TargetPath;

  std::shared_ptr<sf::Texture> m_ManagedTexture;
  std::unique_ptr<sf::Texture> m_CanvasTexture;
  sf::Image m_SourceImage;
  bool m_HasSourceImage = false;
  sf::Vector2u m_TextureSize{0, 0};

  TextureMetadata m_WorkingMetadata;
  bool m_IsDirty = false;
  bool m_IsFocused = false;
  bool m_FitRequested = false;

  // Unsaved-changes confirmation dialog state
  bool m_ShowUnsavedModal = false;
  bool m_CloseAfterUnsaved = false;

  // Canvas camera (view center in texture pixels)
  float m_Zoom = 1.0f;
  sf::Vector2f m_ViewCenter{0.0f, 0.0f};
  sf::Vector2f m_LastCanvasSize{600.0f, 500.0f};

  // Selection & editing state
  int m_SelectedRegionIndex = -1;
  char m_RegionSearchBuffer[128] = "";
  char m_NameEditBuffer[128] = "";
  bool m_DuplicateNameError = false;

  // Canvas mouse interaction state
  DragMode m_DragMode = DragMode::None;
  ResizeHandle m_ActiveResizeHandle = ResizeHandle::None;
  sf::Vector2i m_DragStartTexel{0, 0};
  sf::Vector2i m_DragCurrentTexel{0, 0};
  sf::IntRect m_DragOriginalRect{{0, 0}, {0, 0}};

  // Grid Slicing popup state
  bool m_OpenSlicePopup = false;
  bool m_SlicePopupOpen = false;
  SliceConfig m_SliceConfig;
};

} // namespace Elysium
