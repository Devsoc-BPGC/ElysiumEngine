#include "AssetManager.hpp"
#include "Log.h"
#include "SpriteEditorPanel.hpp"
#include <SFML/Graphics/Image.hpp>
#include <cstdlib>
#include <filesystem>
#include <iostream>

using namespace Elysium;

namespace {

void Check(bool condition, const std::string &message) {
  if (!condition) {
    std::cerr << "[FAIL] " << message << std::endl;
    std::exit(1);
  }
}

bool HasGraphicsDisplay() {
#if defined(ELYSIUM_PLATFORM_LINUX)
  const char *display = std::getenv("DISPLAY");
  return display != nullptr && display[0] != '\0';
#else
  return true;
#endif
}

std::filesystem::path CreateTempDir(const std::string &name) {
  std::filesystem::path dir = std::filesystem::temp_directory_path() / ("elysium_test_" + name);
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  std::filesystem::create_directories(dir, ec);
  return dir;
}

void CleanupTempDir(const std::filesystem::path &dir) {
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

} // namespace

void TestGridByCellSize() {
  SpriteEditorPanel::SliceConfig cfg;
  cfg.mode = SpriteEditorPanel::SliceMode::GridByCellSize;
  cfg.cellSize = {32, 32};
  cfg.offset = {4, 4};
  cfg.padding = {2, 2};

  // 104x72 with offset 4, cell 32, pad 2:
  // X: 4..36, 38..70, 72..104 -> 3 cols
  // Y: 4..36, 38..70 -> 2 rows (72 fits 70)
  auto rects = SpriteEditorPanel::ComputeGridSliceRects({104, 72}, cfg);
  Check(rects.size() == 6, "GridByCellSize produces 6 cells");
  Check(rects[0] == sf::IntRect({4, 4}, {32, 32}), "Cell 0 matches");
  Check(rects[1] == sf::IntRect({38, 4}, {32, 32}), "Cell 1 matches");
  Check(rects[2] == sf::IntRect({72, 4}, {32, 32}), "Cell 2 matches");
  Check(rects[3] == sf::IntRect({4, 38}, {32, 32}), "Cell 3 matches");
  Check(rects[5] == sf::IntRect({72, 38}, {32, 32}), "Cell 5 matches");

  std::cout << "[PASS] TestGridByCellSize" << std::endl;
}

void TestGridByCellCount() {
  SpriteEditorPanel::SliceConfig cfg;
  cfg.mode = SpriteEditorPanel::SliceMode::GridByCellCount;
  cfg.cellCount = {4, 2};
  cfg.offset = {0, 0};
  cfg.padding = {4, 8};

  // Width: 140 - 3*4 = 128 -> 128 / 4 = 32 px
  // Height: 72 - 1*8 = 64 -> 64 / 2 = 32 px
  auto rects = SpriteEditorPanel::ComputeGridSliceRects({140, 72}, cfg);
  Check(rects.size() == 8, "GridByCellCount produces 8 cells");
  Check(rects[0] == sf::IntRect({0, 0}, {32, 32}), "Count cell (0,0) matches");
  Check(rects[1] == sf::IntRect({36, 0}, {32, 32}), "Count cell (1,0) matches");
  Check(rects[4] == sf::IntRect({0, 40}, {32, 32}), "Count cell (0,1) matches");
  Check(rects[7] == sf::IntRect({108, 40}, {32, 32}), "Count cell (3,1) matches");

  std::cout << "[PASS] TestGridByCellCount" << std::endl;
}

void TestSkipEmptyCellsAndNaming() {
  // 64x32 image: left 32x32 transparent, right 32x32 opaque green
  sf::Image img({64, 32}, sf::Color::Transparent);
  for (unsigned int y = 8; y < 24; ++y) {
    for (unsigned int x = 40; x < 56; ++x) {
      img.setPixel({x, y}, sf::Color::Green);
    }
  }

  SpriteEditorPanel::SliceConfig cfg;
  cfg.mode = SpriteEditorPanel::SliceMode::GridByCellSize;
  cfg.cellSize = {32, 32};
  cfg.skipEmptyCells = true;
  cfg.defaultPivot = {0.5f, 1.0f};

  auto regions = SpriteEditorPanel::GenerateSlicedRegions("Hero", {64, 32}, cfg, &img);
  Check(regions.size() == 1, "skipEmptyCells omits transparent cell");
  Check(regions[0].Name == "Hero_0", "Sequential name Hero_0 assigned");
  Check(regions[0].Rect == sf::IntRect({32, 0}, {32, 32}), "Non-empty cell rect matches");
  Check(regions[0].Pivot == sf::Vector2f(0.5f, 1.0f), "Default pivot applied");

  cfg.skipEmptyCells = false;
  auto allRegions = SpriteEditorPanel::GenerateSlicedRegions("Hero", {64, 32}, cfg, &img);
  Check(allRegions.size() == 2, "With skipEmptyCells=false both cells included");
  Check(allRegions[0].Name == "Hero_0", "First region Hero_0");
  Check(allRegions[1].Name == "Hero_1", "Second region Hero_1");

  std::cout << "[PASS] TestSkipEmptyCellsAndNaming" << std::endl;
}

void TestPanelLifecycleAndMetadataApply() {
  std::filesystem::path dir = CreateTempDir("sprite_editor_panel");
  std::filesystem::path texPath = dir / "sheet.png";

  sf::Image img({64, 64}, sf::Color::Cyan);
  Check(img.saveToFile(texPath), "Saved test sheet.png");

  auto &am = AssetManager::Get();
  am.Init(dir);
  AssetHandle handle = am.GetHandleFromPath("sheet.png");
  Check(static_cast<uint64_t>(handle) != 0, "Registered sheet.png");

  // Pre-seed metadata via AssetManager
  auto &storedMeta = am.GetTextureMetadata(handle);
  SpriteRegion r;
  r.Name = "InitRegion";
  r.Rect = sf::IntRect({0, 0}, {16, 16});
  storedMeta.AddOrUpdateRegion(r);
  Check(am.SaveTextureMetadata(handle), "Saved initial .elymeta");

  SpriteEditorPanel panel;
  Check(!panel.isOpen, "SpriteEditorPanel starts closed");
  Check(!panel.HasUnsavedChanges(), "SpriteEditorPanel starts clean");

  if (HasGraphicsDisplay()) {
    panel.Open(handle);
    Check(panel.isOpen, "Open() sets isOpen = true");
    Check(!panel.HasUnsavedChanges(), "Newly opened panel has no unsaved changes");
    Check(panel.GetWorkingMetadata().Regions.size() == 1, "Loaded 1 existing region");
    Check(panel.GetWorkingMetadata().FindRegion("InitRegion") != nullptr,
          "Working copy contains InitRegion");

    panel.RevertChanges();
    Check(!panel.HasUnsavedChanges(), "RevertChanges keeps clean state");
  }

  panel.ClearTarget();
  Check(!panel.isOpen, "ClearTarget closes panel");
  Check(panel.GetTargetHandle() == 0, "ClearTarget resets target handle");

  am.Shutdown();
  CleanupTempDir(dir);
  std::cout << "[PASS] TestPanelLifecycleAndMetadataApply" << std::endl;
}

int main() {
  Elysium::Log::Init();
  std::cout << "Running Elysium SpriteEditorPanel Tests...\n";
  TestGridByCellSize();
  TestGridByCellCount();
  TestSkipEmptyCellsAndNaming();
  TestPanelLifecycleAndMetadataApply();
  std::cout << "\nAll SpriteEditorPanel tests PASSED successfully!\n";
  return 0;
}
