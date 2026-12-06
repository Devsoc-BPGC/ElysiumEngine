#pragma once

#include "Core.hpp"
#include "UUID.hpp"
#include <SFML/Graphics/Rect.hpp>
#include <SFML/System/Vector2.hpp>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Elysium {

using AssetHandle = UUID;

/**
 * @brief Four-component integer vector (Left, Right, Top, Bottom margins).
 */
struct ELYSIUM_API Vector4i {
  int x = 0;
  int y = 0;
  int z = 0;
  int w = 0;

  constexpr bool operator==(const Vector4i &) const = default;
};

} // namespace Elysium

namespace sf {
using Vector4i = ::Elysium::Vector4i;
} // namespace sf

namespace Elysium {

/**
 * @brief Named sub-sprite region within a source texture or sprite sheet.
 */
struct ELYSIUM_API SpriteRegion {
  std::string Name;
  sf::IntRect Rect{{0, 0}, {0, 0}};
  sf::Vector2f Pivot{0.5f, 0.5f};
  sf::Vector4i Border{0, 0, 0, 0}; // Left, Right, Top, Bottom in pixels

  bool operator==(const SpriteRegion &) const = default;
};

/**
 * @brief Non-destructive per-texture metadata stored alongside texture assets (.elymeta).
 */
struct ELYSIUM_API TextureMetadata {
  AssetHandle TextureHandle = 0;
  bool FilterSmooth = false;
  std::vector<SpriteRegion> Regions;

  SpriteRegion *FindRegion(std::string_view name);
  const SpriteRegion *FindRegion(std::string_view name) const;
  void AddOrUpdateRegion(const SpriteRegion &region);
  bool RemoveRegion(std::string_view name);
  [[nodiscard]] bool HasRegions() const { return !Regions.empty(); }

  bool operator==(const TextureMetadata &) const = default;
};

/**
 * @brief Serializer and deserializer for .elymeta texture metadata sidecar files.
 */
class ELYSIUM_API TextureMetadataSerializer {
public:
  /**
   * @brief Returns the sidecar .elymeta path for a given texture file path.
   */
  static std::filesystem::path GetMetaPath(const std::filesystem::path &texturePath);

  static bool Serialize(const TextureMetadata &metadata,
                        const std::filesystem::path &metaFilePath);
  static bool Deserialize(const std::filesystem::path &metaFilePath,
                          TextureMetadata &outMetadata);

  static bool SerializeForTexture(const TextureMetadata &metadata,
                                  const std::filesystem::path &texturePath);
  static bool DeserializeForTexture(const std::filesystem::path &texturePath,
                                    TextureMetadata &outMetadata);
};

} // namespace Elysium
