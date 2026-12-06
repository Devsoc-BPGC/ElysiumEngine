#include "AssetManager.hpp"
#include "Command.hpp"
#include "CommandHistory.hpp"
#include "GameObject.hpp"
#include "Log.h"
#include "Scene.hpp"
#include "SimpleRenderer.hpp"
#include "SpriteRenderer.hpp"
#include "TextureMetadata.hpp"
#include <SFML/Graphics/Image.hpp>
#include <SFML/Graphics/RenderTexture.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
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

bool CreateSplitColorPng(const std::filesystem::path &filePath) {
  // 64x64 image: left half (x < 32) is solid Red, right half (x >= 32) is solid Blue.
  sf::Image img({64, 64}, sf::Color::Red);
  for (unsigned int y = 0; y < 64; ++y) {
    for (unsigned int x = 32; x < 64; ++x) {
      img.setPixel({x, y}, sf::Color::Blue);
    }
  }
  return img.saveToFile(filePath);
}

} // namespace

void TestTextureMetadataModel() {
  TextureMetadata meta;
  meta.TextureHandle = 42;
  Check(!meta.FilterSmooth, "Default FilterSmooth is false");
  Check(!meta.HasRegions(), "Default metadata has no regions");

  SpriteRegion r1;
  r1.Name = "Player_Idle_0";
  r1.Rect = sf::IntRect({0, 0}, {32, 32});
  r1.Pivot = {0.5f, 1.0f};
  r1.Border = {2, 2, 4, 4};

  meta.AddOrUpdateRegion(r1);
  Check(meta.HasRegions(), "HasRegions is true after adding a region");
  Check(meta.Regions.size() == 1, "Region count is 1");

  const SpriteRegion *found = static_cast<const TextureMetadata &>(meta).FindRegion("Player_Idle_0");
  Check(found != nullptr, "FindRegion locates region by name");
  Check(found->Rect == sf::IntRect({0, 0}, {32, 32}), "Region Rect matches");
  Check(found->Pivot == sf::Vector2f(0.5f, 1.0f), "Region Pivot matches");
  Check(found->Border == sf::Vector4i({2, 2, 4, 4}), "Region Border matches");

  // Update existing region by name
  SpriteRegion r1Updated = r1;
  r1Updated.Rect = sf::IntRect({32, 0}, {32, 48});
  r1Updated.Pivot = {0.25f, 0.75f};
  meta.AddOrUpdateRegion(r1Updated);
  Check(meta.Regions.size() == 1, "AddOrUpdateRegion updates in place");
  Check(meta.FindRegion("Player_Idle_0")->Rect == sf::IntRect({32, 0}, {32, 48}),
        "Updated Rect persisted");
  Check(meta.FindRegion("Player_Idle_0")->Pivot == sf::Vector2f(0.25f, 0.75f),
        "Updated Pivot persisted");

  // Add second and test removal
  SpriteRegion r2;
  r2.Name = "Crate_Main";
  r2.Rect = sf::IntRect({64, 0}, {16, 16});
  meta.AddOrUpdateRegion(r2);
  Check(meta.Regions.size() == 2, "Second region added");

  Check(meta.RemoveRegion("Player_Idle_0"), "RemoveRegion returns true for existing");
  Check(!meta.RemoveRegion("NonExistent"), "RemoveRegion returns false for missing");
  Check(meta.Regions.size() == 1, "Region count decremented to 1");
  Check(meta.FindRegion("Player_Idle_0") == nullptr, "Removed region no longer found");
  Check(meta.FindRegion("Crate_Main") != nullptr, "Remaining region still present");

  std::cout << "[PASS] TestTextureMetadataModel" << std::endl;
}

void TestElymetaSerializationRoundTrip() {
  std::filesystem::path dir = CreateTempDir("elymeta_roundtrip");
  std::filesystem::path texPath = dir / "Textures" / "hero.png";
  std::filesystem::path expectedMetaPath = dir / "Textures" / "hero.png.elymeta";
  Check(TextureMetadataSerializer::GetMetaPath(texPath) == expectedMetaPath,
        "GetMetaPath appends .elymeta sidecar extension");

  TextureMetadata src;
  src.TextureHandle = uint64_t{9876543210123456};
  src.FilterSmooth = true;

  SpriteRegion r1;
  r1.Name = "Player_Idle_0";
  r1.Rect = sf::IntRect({0, 0}, {32, 32});
  r1.Pivot = {0.5f, 1.0f};
  r1.Border = {0, 0, 0, 0};
  src.AddOrUpdateRegion(r1);

  SpriteRegion r2;
  r2.Name = "UI \"Panel\": Slice";
  r2.Rect = sf::IntRect({32, 16}, {64, 48});
  r2.Pivot = {0.0f, 0.25f};
  r2.Border = {8, 8, 6, 10};
  src.AddOrUpdateRegion(r2);

  Check(TextureMetadataSerializer::SerializeForTexture(src, texPath),
        "SerializeForTexture succeeds");
  Check(std::filesystem::exists(expectedMetaPath),
        ".elymeta sidecar file exists on disk");

  TextureMetadata dst;
  Check(TextureMetadataSerializer::DeserializeForTexture(texPath, dst),
        "DeserializeForTexture succeeds");
  Check(dst.TextureHandle == src.TextureHandle, "TextureHandle round-trips");
  Check(dst.FilterSmooth == src.FilterSmooth, "FilterSmooth round-trips");
  Check(dst.Regions.size() == 2, "2 regions round-trip");
  Check(dst.Regions[0] == r1, "First region matches exactly");
  Check(dst.Regions[1] == r2, "Second region (with quotes/colons/borders) matches exactly");

  // Also test empty regions round-trip
  TextureMetadata emptyMeta;
  emptyMeta.TextureHandle = 111;
  emptyMeta.FilterSmooth = false;
  std::filesystem::path emptyTexPath = dir / "Textures" / "empty.png";
  Check(TextureMetadataSerializer::SerializeForTexture(emptyMeta, emptyTexPath),
        "Serialize empty-regions metadata succeeds");

  TextureMetadata emptyLoaded;
  Check(TextureMetadataSerializer::DeserializeForTexture(emptyTexPath, emptyLoaded),
        "Deserialize empty-regions metadata succeeds");
  Check(emptyLoaded.TextureHandle == 111, "Empty-regions TextureHandle matches");
  Check(!emptyLoaded.FilterSmooth, "Empty-regions FilterSmooth is false");
  Check(!emptyLoaded.HasRegions(), "Empty-regions has no regions");

  CleanupTempDir(dir);
  std::cout << "[PASS] TestElymetaSerializationRoundTrip" << std::endl;
}

void TestAssetManagerSidecarIntegration() {
  std::filesystem::path dir = CreateTempDir("asset_manager_sidecar");
  std::filesystem::path texturesDir = dir / "Textures";
  std::filesystem::create_directories(texturesDir);

  std::filesystem::path heroPath = texturesDir / "hero.png";
  Check(CreateSplitColorPng(heroPath), "CreateSplitColorPng writes hero.png");

  // Pre-create .elymeta sidecar with a fixed handle and FilterSmooth = true
  constexpr uint64_t kHeroHandle = 777777;
  TextureMetadata preMeta;
  preMeta.TextureHandle = kHeroHandle;
  preMeta.FilterSmooth = true;
  SpriteRegion rightHalf;
  rightHalf.Name = "RightHalf";
  rightHalf.Rect = sf::IntRect({32, 0}, {32, 64});
  rightHalf.Pivot = {0.5f, 1.0f};
  rightHalf.Border = {1, 2, 3, 4};
  preMeta.AddOrUpdateRegion(rightHalf);
  Check(TextureMetadataSerializer::SerializeForTexture(preMeta, heroPath),
        "Pre-create hero.png.elymeta");

  auto &am = AssetManager::Get();
  am.Init(dir);

  // Sidecar .elymeta must NOT be registered as a separate asset
  auto allAssets = am.GetAssetsByType(AssetType::None);
  Check(allAssets.size() == 1, "Only hero.png is registered (sidecar .elymeta ignored)");
  Check(allAssets[0].handle == kHeroHandle, "Registered texture preserved handle from .elymeta");

  // Metadata is auto-loaded and handle is preserved
  const auto &loadedMeta = am.GetTextureMetadata(kHeroHandle);
  Check(loadedMeta.FilterSmooth == true, "Auto-loaded FilterSmooth is true");
  Check(loadedMeta.HasRegions(), "Auto-loaded metadata has regions");
  Check(loadedMeta.FindRegion("RightHalf") != nullptr, "RightHalf region loaded");
  Check(loadedMeta.FindRegion("RightHalf")->Border == sf::Vector4i({1, 2, 3, 4}),
        "RightHalf 9-slice Border loaded");

  std::shared_ptr<sf::Texture> sfTex = nullptr;
  if (HasGraphicsDisplay()) {
    sfTex = am.Load<sf::Texture>(kHeroHandle);
    Check(sfTex != nullptr, "Loaded sf::Texture from AssetManager");
    Check(sfTex->isSmooth() == true, "Loaded sf::Texture has FilterSmooth = true applied");
  }

  // Mutate metadata and save -> updates cached sf::Texture::isSmooth() and persists .elymeta
  auto &mutableMeta = am.GetTextureMetadata(kHeroHandle);
  mutableMeta.FilterSmooth = false;
  SpriteRegion leftHalf;
  leftHalf.Name = "LeftHalf";
  leftHalf.Rect = sf::IntRect({0, 0}, {32, 64});
  leftHalf.Pivot = {0.5f, 0.5f};
  mutableMeta.AddOrUpdateRegion(leftHalf);
  Check(am.SaveTextureMetadata(kHeroHandle), "SaveTextureMetadata succeeds");
  if (sfTex) {
    Check(sfTex->isSmooth() == false, "Cached sf::Texture smooth flag updated immediately");
  }

  // Reload project assets and verify persistence
  am.ReloadProjectAssets(dir);
  const auto &reloadedMeta = am.GetTextureMetadata(kHeroHandle);
  Check(reloadedMeta.FilterSmooth == false, "Reloaded FilterSmooth is false");
  Check(reloadedMeta.Regions.size() == 2, "Reloaded metadata has 2 regions");
  Check(reloadedMeta.FindRegion("LeftHalf") != nullptr, "Reloaded metadata contains LeftHalf");

  if (HasGraphicsDisplay()) {
    auto reloadedTex = am.Load<sf::Texture>(kHeroHandle);
    Check(reloadedTex != nullptr, "Reloaded sf::Texture succeeds");
    Check(reloadedTex->isSmooth() == false, "Reloaded sf::Texture has FilterSmooth = false");
  }

  am.Shutdown();
  CleanupTempDir(dir);
  std::cout << "[PASS] TestAssetManagerSidecarIntegration" << std::endl;
}

void TestSubRegionRenderingAndPivotPicking() {
  std::filesystem::path dir = CreateTempDir("subregion_render_pick");
  std::filesystem::path atlasPath = dir / "atlas.png";
  Check(CreateSplitColorPng(atlasPath), "CreateSplitColorPng writes atlas.png");

  auto &am = AssetManager::Get();
  am.Init(dir);
  AssetHandle atlasHandle = am.GetHandleFromPath("atlas.png");
  Check(static_cast<uint64_t>(atlasHandle) != 0, "atlas.png registered with valid handle");

  auto &meta = am.GetTextureMetadata(atlasHandle);
  SpriteRegion rightRegion;
  rightRegion.Name = "BlueHalf";
  rightRegion.Rect = sf::IntRect({32, 0}, {32, 64});
  rightRegion.Pivot = {0.5f, 1.0f}; // Bottom-center pivot
  meta.AddOrUpdateRegion(rightRegion);
  Check(am.SaveTextureMetadata(atlasHandle), "Saved atlas.png.elymeta");

  Scene scene;
  SimpleRenderer renderer(50.0f);
  renderer.drawCameraFrustum = false;
  renderer.drawPhysicsColliders = false;

  auto entity = std::make_shared<GameObject>("AtlasSprite");
  entity->GetTransform().SetLocalPosition({4.0f, 4.0f, 0.0f});
  auto &sprite = entity->AddComponent<SpriteRenderer>();
  sprite.SetTextureHandle(atlasHandle);
  sprite.isTextured = true;
  sprite.size = {2.0f, 2.0f}; // 2m x 2m -> 100px x 100px at 50 ppm
  sprite.Pivot = {0.5f, 0.5f};
  sprite.RegionName = "BlueHalf";
  sprite.UseRegionPivot = true;
  scene.AddGameObject(entity);
  scene.UpdateTransforms();

  // With bottom-center pivot (0.5, 1.0) at (4.0, 4.0) and size 2x2:
  // X spans [3.0, 5.0], Y spans [2.0, 4.0].
  Check(renderer.PickEntity(scene, Vec2(4.0f, 2.5f)) == entity,
        "PickEntity hits upper half when UseRegionPivot = true (bottom-center)");
  Check(renderer.PickEntity(scene, Vec2(4.0f, 4.5f)) == nullptr,
        "PickEntity misses below bottom edge when UseRegionPivot = true");

  // With UseRegionPivot = false, fallback to sprite.Pivot (0.5, 0.5):
  // Y spans [3.0, 5.0].
  sprite.UseRegionPivot = false;
  Check(renderer.PickEntity(scene, Vec2(4.0f, 4.5f)) == entity,
        "PickEntity hits lower half when UseRegionPivot = false");
  Check(renderer.PickEntity(scene, Vec2(4.0f, 2.5f)) == nullptr,
        "PickEntity misses above top edge when UseRegionPivot = false");
  sprite.UseRegionPivot = true;

  // Verify Clone preserves sub-region fields
  sprite.CustomRect = sf::IntRect({4, 8}, {16, 24});
  auto clonedEntity = entity->Clone();
  auto *clonedSprite = clonedEntity->GetComponent<SpriteRenderer>();
  Check(clonedSprite != nullptr, "Cloned entity has SpriteRenderer");
  Check(clonedSprite->RegionName == "BlueHalf", "Cloned SpriteRenderer keeps RegionName");
  Check(clonedSprite->CustomRect == sf::IntRect({4, 8}, {16, 24}),
        "Cloned SpriteRenderer keeps CustomRect");
  Check(clonedSprite->UseRegionPivot == true, "Cloned SpriteRenderer keeps UseRegionPivot");
  sprite.CustomRect = sf::IntRect({0, 0}, {0, 0});

  // Verify rendering to an offscreen RenderTexture draws the blue right-half region
  if (HasGraphicsDisplay()) {
    sf::RenderTexture target;
    if (target.resize({400, 400})) {
      renderer.Render(target, scene);
      target.display();
      Check(renderer.drawCalls >= 1, "Renderer submitted draw call for sub-region sprite");

      // At 50 ppm, entity position (4.0m, 4.0m) with bottom-center pivot places
      // sprite center at (4.0m, 3.0m) -> pixel (200, 150)
      sf::Image captured = target.getTexture().copyToImage();
      sf::Color centerPx = captured.getPixel({200, 150});
      Check(centerPx.b > 200 && centerPx.r < 50,
            "Rendered pixel samples BlueHalf region color");

      // Test CustomRect fallback when RegionName is empty (left half = Red)
      sprite.RegionName.clear();
      sprite.CustomRect = sf::IntRect({0, 0}, {32, 64});
      renderer.Render(target, scene);
      target.display();
      sf::Image capturedCustom = target.getTexture().copyToImage();
      // With sprite.Pivot = {0.5, 0.5} at (4.0, 4.0) -> pixel (200, 200)
      sf::Color customPx = capturedCustom.getPixel({200, 200});
      Check(customPx.r > 200 && customPx.b < 50,
            "Rendered pixel samples CustomRect left-half Red color");
    }
  }

  am.Shutdown();
  CleanupTempDir(dir);
  std::cout << "[PASS] TestSubRegionRenderingAndPivotPicking" << std::endl;
}

void TestSpriteTextureAssignmentCommand() {
  Scene scene;
  CommandHistory history;

  auto entity = std::make_shared<GameObject>("SpriteEntity");
  auto &sprite = entity->AddComponent<SpriteRenderer>(sf::Color::White, sf::Vector2f(1.0f, 1.0f));
  scene.AddGameObject(entity);

  struct TextureState {
    AssetHandle handle = 0;
    std::string region;
  };

  auto applyState = [](GameObject &g, const TextureState &state) {
    if (auto *s = g.GetComponent<SpriteRenderer>()) {
      s->SetTextureHandle(state.handle);
      s->RegionName = state.region;
      s->isTextured = (static_cast<uint64_t>(state.handle) != 0);
    }
  };

  TextureState oldState{0, ""};
  TextureState newState{123456, "Idle_0"};

  history.ExecuteCommand(std::make_unique<PropertyChangeCommand<TextureState>>(
      scene, entity->GetUUID(), oldState, newState, applyState, "Assign Texture"));

  Check(sprite.textureHandle == 123456, "ExecuteCommand immediately assigns textureHandle");
  Check(sprite.RegionName == "Idle_0", "ExecuteCommand immediately assigns RegionName");
  Check(sprite.isTextured, "ExecuteCommand sets isTextured");

  Check(history.Undo(), "Undo texture assignment succeeds");
  Check(sprite.textureHandle == 0, "Undo restores textureHandle to 0");
  Check(sprite.RegionName.empty(), "Undo restores empty RegionName");
  Check(!sprite.isTextured, "Undo clears isTextured");

  Check(history.Redo(), "Redo texture assignment succeeds");
  Check(sprite.textureHandle == 123456, "Redo restores textureHandle");
  Check(sprite.RegionName == "Idle_0", "Redo restores RegionName");
  Check(sprite.isTextured, "Redo restores isTextured");

  std::cout << "[PASS] TestSpriteTextureAssignmentCommand" << std::endl;
}

int main() {
  Elysium::Log::Init();
  std::cout << "Running Elysium TextureMetadata & Sub-Region Tests...\n";
  TestTextureMetadataModel();
  TestElymetaSerializationRoundTrip();
  TestAssetManagerSidecarIntegration();
  TestSubRegionRenderingAndPivotPicking();
  TestSpriteTextureAssignmentCommand();
  std::cout << "\nAll TextureMetadata tests PASSED successfully!\n";
  return 0;
}
