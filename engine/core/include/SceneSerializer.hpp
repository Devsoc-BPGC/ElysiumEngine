#pragma once

#include "Core.hpp"
#include "CoreMath.hpp"
#include "Scene.hpp"
#include "UUID.hpp"
#include <SFML/Graphics/Color.hpp>
#include <SFML/Graphics/Rect.hpp>
#include <SFML/System/Vector2.hpp>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#endif
#include <yaml-cpp/yaml.h>
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

namespace YAML {

template <> struct convert<sf::Vector2f> {
  static Node encode(const sf::Vector2f &rhs) {
    Node node;
    node.push_back(rhs.x);
    node.push_back(rhs.y);
    node.SetStyle(EmitterStyle::Flow);
    return node;
  }

  static bool decode(const Node &node, sf::Vector2f &rhs) {
    if (!node.IsSequence() || node.size() != 2) {
      return false;
    }
    rhs.x = node[0].as<float>();
    rhs.y = node[1].as<float>();
    return true;
  }
};

template <> struct convert<sf::Color> {
  static Node encode(const sf::Color &rhs) {
    Node node;
    node.push_back(static_cast<int>(rhs.r));
    node.push_back(static_cast<int>(rhs.g));
    node.push_back(static_cast<int>(rhs.b));
    node.push_back(static_cast<int>(rhs.a));
    node.SetStyle(EmitterStyle::Flow);
    return node;
  }

  static bool decode(const Node &node, sf::Color &rhs) {
    if (!node.IsSequence() || node.size() != 4) {
      return false;
    }
    auto clampChannel = [](int val) -> std::uint8_t {
      return static_cast<std::uint8_t>(std::clamp(val, 0, 255));
    };
    rhs.r = clampChannel(node[0].as<int>());
    rhs.g = clampChannel(node[1].as<int>());
    rhs.b = clampChannel(node[2].as<int>());
    rhs.a = clampChannel(node[3].as<int>());
    return true;
  }
};

template <> struct convert<sf::IntRect> {
  static Node encode(const sf::IntRect &rhs) {
    Node node;
    node.push_back(rhs.position.x);
    node.push_back(rhs.position.y);
    node.push_back(rhs.size.x);
    node.push_back(rhs.size.y);
    node.SetStyle(EmitterStyle::Flow);
    return node;
  }

  static bool decode(const Node &node, sf::IntRect &rhs) {
    if (!node.IsSequence() || node.size() != 4) {
      return false;
    }
    rhs = sf::IntRect({node[0].as<int>(), node[1].as<int>()},
                      {node[2].as<int>(), node[3].as<int>()});
    return true;
  }
};

template <> struct convert<Elysium::UUID> {
  static Node encode(const Elysium::UUID &rhs) {
    return Node(static_cast<std::uint64_t>(rhs));
  }

  static bool decode(const Node &node, Elysium::UUID &rhs) {
    if (!node.IsScalar()) {
      return false;
    }
    rhs = Elysium::UUID(node.as<std::uint64_t>());
    return true;
  }
};

template <> struct convert<Vec2> {
  static Node encode(const Vec2 &rhs) {
    Node node;
    node.push_back(rhs.x);
    node.push_back(rhs.y);
    node.SetStyle(EmitterStyle::Flow);
    return node;
  }

  static bool decode(const Node &node, Vec2 &rhs) {
    if (!node.IsSequence() || node.size() != 2) {
      return false;
    }
    rhs.x = node[0].as<float>();
    rhs.y = node[1].as<float>();
    return true;
  }
};

template <> struct convert<Vec3> {
  static Node encode(const Vec3 &rhs) {
    Node node;
    node.push_back(rhs.x);
    node.push_back(rhs.y);
    node.push_back(rhs.z);
    node.SetStyle(EmitterStyle::Flow);
    return node;
  }

  static bool decode(const Node &node, Vec3 &rhs) {
    if (!node.IsSequence() || node.size() != 3) {
      return false;
    }
    rhs.x = node[0].as<float>();
    rhs.y = node[1].as<float>();
    rhs.z = node[2].as<float>();
    return true;
  }
};

template <> struct convert<Quat> {
  static Node encode(const Quat &rhs) {
    Node node;
    node.push_back(rhs.w);
    node.push_back(rhs.x);
    node.push_back(rhs.y);
    node.push_back(rhs.z);
    node.SetStyle(EmitterStyle::Flow);
    return node;
  }

  static bool decode(const Node &node, Quat &rhs) {
    if (!node.IsSequence() || node.size() != 4) {
      return false;
    }
    rhs.w = node[0].as<float>();
    rhs.x = node[1].as<float>();
    rhs.y = node[2].as<float>();
    rhs.z = node[3].as<float>();
    return true;
  }
};

ELYSIUM_API Emitter &operator<<(Emitter &out, const sf::Vector2f &v);
ELYSIUM_API Emitter &operator<<(Emitter &out, const sf::Color &c);
ELYSIUM_API Emitter &operator<<(Emitter &out, const sf::IntRect &r);
ELYSIUM_API Emitter &operator<<(Emitter &out, const Elysium::UUID &uuid);
ELYSIUM_API Emitter &operator<<(Emitter &out, const Vec2 &v);
ELYSIUM_API Emitter &operator<<(Emitter &out, const Vec3 &v);
ELYSIUM_API Emitter &operator<<(Emitter &out, const Quat &q);

} // namespace YAML

namespace Elysium {

/**
 * @brief Deterministic YAML serializer and deserializer for Elysium scenes (.elyscene).
 */
class ELYSIUM_API SceneSerializer {
public:
  explicit SceneSerializer(Scene *scene);
  explicit SceneSerializer(Scene &scene);

  bool Serialize(const std::filesystem::path &filepath) const;
  bool Deserialize(const std::filesystem::path &filepath);

  [[nodiscard]] std::string SerializeToString() const;
  bool DeserializeFromString(const std::string &yamlData);

private:
  Scene *m_Scene = nullptr;
};

} // namespace Elysium
