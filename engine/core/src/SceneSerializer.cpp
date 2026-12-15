#include "elypch.hpp"
#include "SceneSerializer.hpp"
#include "AssetManager.hpp"
#include "AudioSourceComponent.hpp"
#include "CameraComponent.hpp"
#include "Collider.hpp"
#include "GameObject.hpp"
#include "RigidBody.hpp"
#include "SpriteRenderer.hpp"
#include "TransformComponent.hpp"
#include <algorithm>
#include <cctype>
#include <limits>
#include <unordered_map>
#include <unordered_set>

namespace YAML {

Emitter &operator<<(Emitter &out, const sf::Vector2f &v) {
  out << Flow << BeginSeq << v.x << v.y << EndSeq;
  return out;
}

Emitter &operator<<(Emitter &out, const sf::Color &c) {
  out << Flow << BeginSeq << static_cast<int>(c.r) << static_cast<int>(c.g)
      << static_cast<int>(c.b) << static_cast<int>(c.a) << EndSeq;
  return out;
}

Emitter &operator<<(Emitter &out, const sf::IntRect &r) {
  out << Flow << BeginSeq << r.position.x << r.position.y << r.size.x << r.size.y
      << EndSeq;
  return out;
}

Emitter &operator<<(Emitter &out, const Elysium::UUID &uuid) {
  out << static_cast<std::uint64_t>(uuid);
  return out;
}

Emitter &operator<<(Emitter &out, const Vec2 &v) {
  out << Flow << BeginSeq << v.x << v.y << EndSeq;
  return out;
}

Emitter &operator<<(Emitter &out, const Vec3 &v) {
  out << Flow << BeginSeq << v.x << v.y << v.z << EndSeq;
  return out;
}

Emitter &operator<<(Emitter &out, const Quat &q) {
  out << Flow << BeginSeq << q.w << q.x << q.y << q.z << EndSeq;
  return out;
}

} // namespace YAML

namespace Elysium {

namespace {

std::string ToLowerCopy(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

void SerializeCollider(YAML::Emitter &out, const Collider &col) {
  out << YAML::BeginMap;
  if (col.type == ColliderType::Sphere) {
    out << YAML::Key << "Type" << YAML::Value << "Sphere";
    out << YAML::Key << "Radius" << YAML::Value << col.radius;
  } else if (col.type == ColliderType::Box) {
    out << YAML::Key << "Type" << YAML::Value << "Box";
    out << YAML::Key << "HalfExtents" << YAML::Value << col.halfExtents;
  } else if (col.type == ColliderType::Polygon) {
    out << YAML::Key << "Type" << YAML::Value << "Polygon";
    out << YAML::Key << "Vertices" << YAML::Value << YAML::BeginSeq;
    for (const auto &v : col.localVertices) {
      out << v;
    }
    out << YAML::EndSeq;
  }
  out << YAML::Key << "Offset" << YAML::Value << col.offset;
  out << YAML::Key << "Mass" << YAML::Value << col.mass;
  out << YAML::EndMap;
}

bool DeserializeCollider(const YAML::Node &colNode, Collider &outCollider) {
  if (!colNode || !colNode.IsMap()) {
    return false;
  }

  const std::string typeStr =
      ToLowerCopy(colNode["Type"] ? colNode["Type"].as<std::string>("Box")
                                  : std::string("Box"));

  Vec2 offset(0.0f, 0.0f);
  if (colNode["Offset"]) {
    offset = colNode["Offset"].as<Vec2>();
  }

  const bool hasMass = static_cast<bool>(colNode["Mass"]);
  const float savedMass = hasMass ? colNode["Mass"].as<float>(0.0f) : 0.0f;

  if (typeStr == "sphere" || typeStr == "circle") {
    const float radius = colNode["Radius"] ? colNode["Radius"].as<float>(0.5f) : 0.5f;
    const float area = PI * radius * radius;
    const float density =
        (hasMass && area > EPSILON) ? (savedMass / area) : 1.0f;
    outCollider =
        Collider::CreateSphere(radius, density, Vec3(offset.x, offset.y, 0.0f));
    if (hasMass && savedMass <= 0.0f) {
      outCollider.mass = 0.0f;
      outCollider.localInertiaTensor.Zero();
    }
    return true;
  }

  if (typeStr == "box") {
    Vec3 halfExtents(0.5f, 0.5f, 0.0f);
    if (colNode["HalfExtents"]) {
      const YAML::Node &extNode = colNode["HalfExtents"];
      if (extNode.IsSequence() && extNode.size() == 2) {
        const Vec2 ext2 = extNode.as<Vec2>();
        halfExtents = Vec3(ext2.x, ext2.y, 0.0f);
      } else {
        halfExtents = extNode.as<Vec3>();
      }
    } else if (colNode["Size"]) {
      const Vec2 size = colNode["Size"].as<Vec2>();
      halfExtents = Vec3(size.x * 0.5f, size.y * 0.5f, 0.0f);
    }

    const float area = (2.0f * halfExtents.x) * (2.0f * halfExtents.y);
    const float density =
        (hasMass && area > EPSILON) ? (savedMass / area) : 1.0f;
    outCollider =
        Collider::CreateBox(halfExtents, density, Vec3(offset.x, offset.y, 0.0f));
    if (hasMass && savedMass <= 0.0f) {
      outCollider.mass = 0.0f;
      outCollider.localInertiaTensor.Zero();
    }
    return true;
  }

  if (typeStr == "polygon") {
    std::vector<Vec3> verts;
    if (const YAML::Node &vertsNode = colNode["Vertices"];
        vertsNode && vertsNode.IsSequence()) {
      verts.reserve(vertsNode.size());
      for (const auto &vNode : vertsNode) {
        if (vNode.IsSequence() && vNode.size() == 2) {
          const Vec2 v2 = vNode.as<Vec2>();
          verts.emplace_back(v2.x, v2.y, 0.0f);
        } else {
          verts.push_back(vNode.as<Vec3>());
        }
      }
    }
    if (verts.size() < 3) {
      return false;
    }

    outCollider.type = ColliderType::Polygon;
    outCollider.localVertices = std::move(verts);
    outCollider.SetOffset(offset);
    outCollider.RecalculateProperties(1.0f);
    if (hasMass && outCollider.mass > EPSILON) {
      const float area = outCollider.mass; // computed at density 1.0
      outCollider.RecalculateProperties(savedMass / area);
    }
    return true;
  }

  return false;
}

void SerializeEntity(YAML::Emitter &out, const GameObject &entity) {
  out << YAML::BeginMap;
  out << YAML::Key << "Entity" << YAML::Value << entity.GetUUID();
  out << YAML::Key << "Name" << YAML::Value << entity.name;
  out << YAML::Key << "Active" << YAML::Value << entity.active;
  out << YAML::Key << "ParentUUID" << YAML::Value
      << entity.GetTransform().ParentHandle;

  // TransformComponent
  {
    out << YAML::Key << "TransformComponent" << YAML::Value << YAML::BeginMap;
    out << YAML::Key << "Position" << YAML::Value << entity.position;
    out << YAML::Key << "Rotation" << YAML::Value << entity.rotation;
    out << YAML::Key << "Scale" << YAML::Value << entity.scale;
    if (!entity.GetTransform().ChildrenHandles.empty()) {
      out << YAML::Key << "Children" << YAML::Value << YAML::Flow
          << YAML::BeginSeq;
      for (const auto &childUUID : entity.GetTransform().ChildrenHandles) {
        out << childUUID;
      }
      out << YAML::EndSeq;
    }
    out << YAML::EndMap;
  }

  // SpriteRendererComponent
  if (const auto *sprite =
          const_cast<GameObject &>(entity).GetComponent<SpriteRenderer>()) {
    out << YAML::Key << "SpriteRendererComponent" << YAML::Value
        << YAML::BeginMap;
    out << YAML::Key << "Color" << YAML::Value << sprite->color;
    out << YAML::Key << "Size" << YAML::Value << sprite->size;
    out << YAML::Key << "Radius" << YAML::Value << sprite->radius;
    out << YAML::Key << "IsCircle" << YAML::Value << sprite->isCircle;
    out << YAML::Key << "IsTextured" << YAML::Value << sprite->isTextured;
    out << YAML::Key << "TextureHandle" << YAML::Value
        << Elysium::UUID(sprite->textureHandle);
    out << YAML::Key << "LocalPositionOffset" << YAML::Value
        << sprite->LocalPositionOffset;
    out << YAML::Key << "LocalRotationOffset" << YAML::Value
        << sprite->LocalRotationOffset;
    out << YAML::Key << "LocalScaleOffset" << YAML::Value
        << sprite->LocalScaleOffset;
    out << YAML::Key << "Pivot" << YAML::Value << sprite->Pivot;
    out << YAML::Key << "RegionName" << YAML::Value << sprite->RegionName;
    out << YAML::Key << "CustomRect" << YAML::Value << sprite->CustomRect;
    out << YAML::Key << "UseRegionPivot" << YAML::Value
        << sprite->UseRegionPivot;
    out << YAML::EndMap;
  }

  // CameraComponent
  if (const auto *cam =
          const_cast<GameObject &>(entity).GetComponent<CameraComponent>()) {
    out << YAML::Key << "CameraComponent" << YAML::Value << YAML::BeginMap;
    out << YAML::Key << "IsPrimary" << YAML::Value << cam->Primary;
    out << YAML::Key << "OrthographicSize" << YAML::Value
        << cam->Camera.GetOrthographicSize();
    out << YAML::Key << "NearClip" << YAML::Value
        << cam->Camera.GetNearClip();
    out << YAML::Key << "FarClip" << YAML::Value << cam->Camera.GetFarClip();
    out << YAML::Key << "AspectRatio" << YAML::Value
        << cam->Camera.GetAspectRatio();
    out << YAML::Key << "BackgroundColor" << YAML::Value << cam->ClearColor;
    out << YAML::Key << "FixedAspectRatio" << YAML::Value
        << cam->FixedAspectRatio;
    out << YAML::EndMap;
  }

  // RigidBody2D & Collider2D
  if (entity.rigidBody) {
    const auto &rb = *entity.rigidBody;
    out << YAML::Key << "RigidBody2D" << YAML::Value << YAML::BeginMap;
    out << YAML::Key << "BodyType" << YAML::Value
        << (rb.isStatic ? "Static" : "Dynamic");
    out << YAML::Key << "Mass" << YAML::Value << rb.mass;
    out << YAML::Key << "Restitution" << YAML::Value << rb.restitution;
    out << YAML::Key << "Friction" << YAML::Value << rb.friction;
    out << YAML::Key << "LinearVelocity" << YAML::Value << rb.linearVelocity;
    out << YAML::Key << "AngularVelocity" << YAML::Value << rb.angularVelocity;
    out << YAML::Key << "Colliders" << YAML::Value << YAML::BeginSeq;
    for (const auto &col : rb.colliders) {
      SerializeCollider(out, col);
    }
    out << YAML::EndSeq;
    out << YAML::EndMap;
  }

  // AudioSourceComponent
  if (const auto *audio =
          const_cast<GameObject &>(entity).GetComponent<AudioSourceComponent>()) {
    out << YAML::Key << "AudioSourceComponent" << YAML::Value << YAML::BeginMap;
    out << YAML::Key << "Filepath" << YAML::Value << audio->filepath;
    out << YAML::Key << "Volume" << YAML::Value << audio->volume;
    out << YAML::Key << "Pitch" << YAML::Value << audio->pitch;
    out << YAML::Key << "PlayOnAwake" << YAML::Value << audio->playOnAwake;
    out << YAML::Key << "Loop" << YAML::Value << audio->loop;
    out << YAML::Key << "IsSpatial" << YAML::Value << audio->isSpatial;
    out << YAML::Key << "MinDistance" << YAML::Value << audio->minDistance;
    out << YAML::Key << "Attenuation" << YAML::Value << audio->attenuation;
    out << YAML::EndMap;
  }

  out << YAML::EndMap;
}

} // namespace

SceneSerializer::SceneSerializer(Scene *scene) : m_Scene(scene) {}

SceneSerializer::SceneSerializer(Scene &scene) : m_Scene(&scene) {}

bool SceneSerializer::Serialize(const std::filesystem::path &filepath) const {
  if (!m_Scene) {
    ELYSIUM_CORE_ERROR("SceneSerializer::Serialize: No scene attached!");
    return false;
  }
  if (filepath.empty()) {
    ELYSIUM_CORE_ERROR("SceneSerializer::Serialize: Empty file path!");
    return false;
  }

  std::error_code ec;
  if (filepath.has_parent_path()) {
    std::filesystem::create_directories(filepath.parent_path(), ec);
  }

  const std::string yamlData = SerializeToString();
  std::ofstream out(filepath);
  if (!out.is_open()) {
    ELYSIUM_CORE_ERROR("SceneSerializer: Failed to open '{}' for writing",
                       filepath.string());
    return false;
  }

  out << yamlData;
  if (!out.good()) {
    ELYSIUM_CORE_ERROR("SceneSerializer: Failed while writing '{}'",
                       filepath.string());
    return false;
  }

  ELYSIUM_CORE_INFO("SceneSerializer: Saved scene '{}' ({} entities) to '{}'",
                    m_Scene->name, m_Scene->objects.size(), filepath.string());
  return true;
}

bool SceneSerializer::Deserialize(const std::filesystem::path &filepath) {
  if (!m_Scene) {
    ELYSIUM_CORE_ERROR("SceneSerializer::Deserialize: No scene attached!");
    return false;
  }

  std::error_code ec;
  if (filepath.empty() || !std::filesystem::exists(filepath, ec)) {
    ELYSIUM_CORE_ERROR("SceneSerializer: Scene file not found: '{}'",
                       filepath.string());
    return false;
  }

  std::ifstream in(filepath);
  if (!in.is_open()) {
    ELYSIUM_CORE_ERROR("SceneSerializer: Failed to open scene file: '{}'",
                       filepath.string());
    return false;
  }

  std::stringstream buffer;
  buffer << in.rdbuf();
  if (!DeserializeFromString(buffer.str())) {
    ELYSIUM_CORE_ERROR("SceneSerializer: Failed to deserialize scene '{}'",
                       filepath.string());
    return false;
  }

  ELYSIUM_CORE_INFO("SceneSerializer: Loaded scene '{}' ({} entities) from '{}'",
                    m_Scene->name, m_Scene->objects.size(), filepath.string());
  return true;
}

std::string SceneSerializer::SerializeToString() const {
  if (!m_Scene) {
    ELYSIUM_CORE_ERROR("SceneSerializer::SerializeToString: No scene attached!");
    return {};
  }

  YAML::Emitter out;
  out.SetFloatPrecision(std::numeric_limits<float>::max_digits10);
  out.SetDoublePrecision(std::numeric_limits<double>::max_digits10);

  out << YAML::BeginMap;
  out << YAML::Key << "Scene" << YAML::Value
      << (m_Scene->name.empty() ? std::string("Untitled") : m_Scene->name);
  out << YAML::Key << "Gravity" << YAML::Value << m_Scene->physicsWorld.gravity;
  out << YAML::Key << "BoundaryCenter" << YAML::Value
      << m_Scene->physicsWorld.boundaryCenter;
  out << YAML::Key << "BoundaryHalfExtents" << YAML::Value
      << m_Scene->physicsWorld.boundaryHalfExtents;
  out << YAML::Key << "BoundaryRotation" << YAML::Value
      << m_Scene->physicsWorld.boundaryRotation;

  out << YAML::Key << "RootEntities" << YAML::Value << YAML::BeginSeq;
  for (const auto &obj : m_Scene->objects) {
    if (obj && obj->GetTransform().ParentHandle == 0) {
      out << obj->GetUUID();
    }
  }
  out << YAML::EndSeq;

  out << YAML::Key << "Entities" << YAML::Value << YAML::BeginSeq;
  for (const auto &obj : m_Scene->objects) {
    if (!obj) {
      continue;
    }
    SerializeEntity(out, *obj);
  }
  out << YAML::EndSeq;

  out << YAML::EndMap;
  return std::string(out.c_str());
}

bool SceneSerializer::DeserializeFromString(const std::string &yamlData) {
  if (!m_Scene) {
    ELYSIUM_CORE_ERROR(
        "SceneSerializer::DeserializeFromString: No scene attached!");
    return false;
  }

  YAML::Node data;
  try {
    data = YAML::Load(yamlData);
  } catch (const YAML::Exception &e) {
    ELYSIUM_CORE_ERROR("SceneSerializer: YAML parse error: {}", e.what());
    return false;
  }

  if (!data || !data.IsMap() || !data["Scene"]) {
    ELYSIUM_CORE_ERROR(
        "SceneSerializer: Invalid scene YAML (missing 'Scene' root key)");
    return false;
  }

  struct PendingEntity {
    std::shared_ptr<GameObject> entity;
    UUID parentUUID{0};
    std::vector<UUID> childOrder;
  };

  try {
    m_Scene->Clear();
    m_Scene->name = data["Scene"].as<std::string>("Untitled");
    m_Scene->physicsWorld.gravity = Vec3(0.0f, -9.81f, 0.0f);
    m_Scene->physicsWorld.boundaryCenter = Vec3(8.0f, 6.0f, 0.0f);
    m_Scene->physicsWorld.boundaryHalfExtents = Vec3(5.0f, 5.0f, 0.0f);
    m_Scene->physicsWorld.boundaryRotation = 0.0f;

    if (data["Gravity"]) {
      m_Scene->physicsWorld.gravity = data["Gravity"].as<Vec3>();
    }
    if (data["BoundaryCenter"]) {
      m_Scene->physicsWorld.boundaryCenter = data["BoundaryCenter"].as<Vec3>();
    }
    if (data["BoundaryHalfExtents"]) {
      m_Scene->physicsWorld.boundaryHalfExtents =
          data["BoundaryHalfExtents"].as<Vec3>();
    }
    if (data["BoundaryRotation"]) {
      m_Scene->physicsWorld.boundaryRotation =
          data["BoundaryRotation"].as<float>();
    }

    std::vector<UUID> rootOrder;
    if (const YAML::Node &rootOrderNode = data["RootEntities"];
        rootOrderNode && rootOrderNode.IsSequence()) {
      rootOrder.reserve(rootOrderNode.size());
      for (const auto &idNode : rootOrderNode) {
        rootOrder.push_back(idNode.as<UUID>());
      }
    }

    std::vector<PendingEntity> pendingEntities;
    if (const YAML::Node &entitiesNode = data["Entities"];
        entitiesNode && entitiesNode.IsSequence()) {
      pendingEntities.reserve(entitiesNode.size());

      // Pass 1: Construct all entities with their original UUIDs and components
      for (const auto &entityNode : entitiesNode) {
        if (!entityNode.IsMap()) {
          continue;
        }

        UUID uuid(0);
        if (entityNode["Entity"]) {
          uuid = entityNode["Entity"].as<UUID>();
        } else if (entityNode["UUID"]) {
          uuid = entityNode["UUID"].as<UUID>();
        }
        if (uuid == 0) {
          uuid = UUID();
        }

        std::string name = "GameObject";
        if (entityNode["Name"]) {
          name = entityNode["Name"].as<std::string>("GameObject");
        } else if (entityNode["Tag"]) {
          name = entityNode["Tag"].as<std::string>("GameObject");
        }

        auto obj = std::make_shared<GameObject>(uuid, name);
        if (entityNode["Active"]) {
          obj->active = entityNode["Active"].as<bool>(true);
        }

        UUID parentUUID(0);
        if (entityNode["ParentUUID"]) {
          parentUUID = entityNode["ParentUUID"].as<UUID>();
        }

        std::vector<UUID> childOrder;
        if (const YAML::Node &tcNode = entityNode["TransformComponent"];
            tcNode && tcNode.IsMap()) {
          if (parentUUID == 0 && tcNode["ParentUUID"]) {
            parentUUID = tcNode["ParentUUID"].as<UUID>();
          }
          if (tcNode["Position"]) {
            obj->position = tcNode["Position"].as<Vec3>();
          }
          if (tcNode["Rotation"]) {
            obj->rotation = tcNode["Rotation"].as<Quat>();
          }
          if (tcNode["Scale"]) {
            obj->scale = tcNode["Scale"].as<Vec3>();
          }
          if (const YAML::Node &childrenNode = tcNode["Children"];
              childrenNode && childrenNode.IsSequence()) {
            for (const auto &cNode : childrenNode) {
              childOrder.push_back(cNode.as<UUID>());
            }
          }

          obj->GetTransform().position = obj->position;
          obj->GetTransform().rotation = obj->rotation;
          obj->GetTransform().scale = obj->scale;
        }

        // SpriteRendererComponent
        if (const YAML::Node &srNode = entityNode["SpriteRendererComponent"];
            srNode && srNode.IsMap()) {
          auto &sprite = obj->AddComponent<SpriteRenderer>();
          if (srNode["Color"]) {
            sprite.color = srNode["Color"].as<sf::Color>();
          }
          if (srNode["Size"]) {
            sprite.size = srNode["Size"].as<sf::Vector2f>();
          }
          if (srNode["Radius"]) {
            sprite.radius = srNode["Radius"].as<float>();
          }
          if (srNode["IsCircle"]) {
            sprite.isCircle = srNode["IsCircle"].as<bool>();
          }
          if (srNode["IsTextured"]) {
            sprite.isTextured = srNode["IsTextured"].as<bool>();
          }
          if (srNode["TextureHandle"]) {
            sprite.textureHandle =
                static_cast<std::uint64_t>(srNode["TextureHandle"].as<UUID>());
          }
          if (srNode["LocalPositionOffset"]) {
            sprite.LocalPositionOffset = srNode["LocalPositionOffset"].as<Vec2>();
          }
          if (srNode["LocalRotationOffset"]) {
            sprite.LocalRotationOffset =
                srNode["LocalRotationOffset"].as<float>();
          }
          if (srNode["LocalScaleOffset"]) {
            sprite.LocalScaleOffset = srNode["LocalScaleOffset"].as<Vec2>();
          }
          if (srNode["Pivot"]) {
            sprite.Pivot = srNode["Pivot"].as<Vec2>();
          }
          if (srNode["RegionName"]) {
            sprite.RegionName = srNode["RegionName"].as<std::string>("");
          }
          if (srNode["CustomRect"]) {
            sprite.CustomRect = srNode["CustomRect"].as<sf::IntRect>();
          }
          if (srNode["UseRegionPivot"]) {
            sprite.UseRegionPivot = srNode["UseRegionPivot"].as<bool>(true);
          }

          if (sprite.textureHandle != 0 &&
              AssetManager::Get().HasAsset(sprite.textureHandle)) {
            if (auto loadedTex =
                    AssetManager::Get().Load<sf::Texture>(sprite.textureHandle)) {
              sprite.texture = std::make_shared<const Texture>(*loadedTex);
            }
          }
        }

        // CameraComponent
        if (const YAML::Node &camNode = entityNode["CameraComponent"];
            camNode && camNode.IsMap()) {
          auto &cam = obj->AddComponent<CameraComponent>();
          if (camNode["IsPrimary"]) {
            cam.Primary = camNode["IsPrimary"].as<bool>(true);
          } else if (camNode["Primary"]) {
            cam.Primary = camNode["Primary"].as<bool>(true);
          }
          if (camNode["FixedAspectRatio"]) {
            cam.FixedAspectRatio = camNode["FixedAspectRatio"].as<bool>(false);
          }
          if (camNode["BackgroundColor"]) {
            cam.ClearColor = camNode["BackgroundColor"].as<sf::Color>();
          } else if (camNode["ClearColor"]) {
            cam.ClearColor = camNode["ClearColor"].as<sf::Color>();
          }

          float orthoSize = cam.Camera.GetOrthographicSize();
          if (camNode["OrthographicSize"]) {
            orthoSize = camNode["OrthographicSize"].as<float>(orthoSize);
          } else if (camNode["Zoom"]) {
            orthoSize = camNode["Zoom"].as<float>(orthoSize);
          }
          const float nearClip =
              camNode["NearClip"]
                  ? camNode["NearClip"].as<float>(cam.Camera.GetNearClip())
                  : cam.Camera.GetNearClip();
          const float farClip =
              camNode["FarClip"]
                  ? camNode["FarClip"].as<float>(cam.Camera.GetFarClip())
                  : cam.Camera.GetFarClip();
          const float aspectRatio =
              camNode["AspectRatio"]
                  ? camNode["AspectRatio"].as<float>(cam.Camera.GetAspectRatio())
                  : cam.Camera.GetAspectRatio();

          cam.Camera.SetOrthographic(orthoSize, nearClip, farClip);
          cam.Camera.SetAspectRatio(aspectRatio);
        }

        // RigidBody2D & Colliders
        const YAML::Node rbNode = entityNode["RigidBody2D"]
                                      ? entityNode["RigidBody2D"]
                                      : entityNode["RigidBody2DComponent"];
        const YAML::Node standaloneColNode = entityNode["Collider2D"];
        if ((rbNode && rbNode.IsMap()) ||
            (standaloneColNode && standaloneColNode.IsMap())) {
          auto &rb = obj->CreateRigidBody();

          if (rbNode && rbNode.IsMap()) {
            if (rbNode["BodyType"]) {
              const std::string bodyType =
                  ToLowerCopy(rbNode["BodyType"].as<std::string>("Dynamic"));
              rb.isStatic = (bodyType == "static");
            } else if (rbNode["IsStatic"]) {
              rb.isStatic = rbNode["IsStatic"].as<bool>(false);
            }

            if (rbNode["Restitution"]) {
              rb.restitution = rbNode["Restitution"].as<float>(0.75f);
            }
            if (rbNode["Friction"]) {
              rb.friction = rbNode["Friction"].as<float>(0.3f);
            }
            if (rbNode["LinearVelocity"]) {
              rb.linearVelocity = rbNode["LinearVelocity"].as<Vec3>();
            }
            if (rbNode["AngularVelocity"]) {
              rb.angularVelocity = rbNode["AngularVelocity"].as<Vec3>();
            }

            if (const YAML::Node &collidersNode = rbNode["Colliders"];
                collidersNode && collidersNode.IsSequence()) {
              for (const auto &cNode : collidersNode) {
                Collider col;
                if (DeserializeCollider(cNode, col)) {
                  rb.AddColliders(col);
                }
              }
            }
          }

          if (standaloneColNode && standaloneColNode.IsMap()) {
            Collider col;
            if (DeserializeCollider(standaloneColNode, col)) {
              rb.AddColliders(col);
            }
          }

          if (rb.isStatic) {
            rb.mass = 0.0f;
            rb.inverseMass = 0.0f;
          } else if (rbNode && rbNode["Mass"]) {
            const float mass = rbNode["Mass"].as<float>(0.0f);
            if (mass > 0.0f) {
              rb.mass = mass;
              rb.inverseMass = 1.0f / mass;
            }
          }
        }

        // AudioSourceComponent
        if (const YAML::Node &audioNode = entityNode["AudioSourceComponent"];
            audioNode && audioNode.IsMap()) {
          auto &audio = obj->AddComponent<AudioSourceComponent>();
          if (audioNode["Filepath"]) {
            audio.filepath = audioNode["Filepath"].as<std::string>("");
          }
          if (audioNode["Volume"]) {
            audio.volume = audioNode["Volume"].as<float>(100.0f);
          }
          if (audioNode["Pitch"]) {
            audio.pitch = audioNode["Pitch"].as<float>(1.0f);
          }
          if (audioNode["PlayOnAwake"]) {
            audio.playOnAwake = audioNode["PlayOnAwake"].as<bool>(false);
          }
          if (audioNode["Loop"]) {
            audio.loop = audioNode["Loop"].as<bool>(false);
          }
          if (audioNode["IsSpatial"]) {
            audio.isSpatial = audioNode["IsSpatial"].as<bool>(false);
          }
          if (audioNode["MinDistance"]) {
            audio.minDistance = audioNode["MinDistance"].as<float>(1.0f);
          }
          if (audioNode["Attenuation"]) {
            audio.attenuation = audioNode["Attenuation"].as<float>(1.0f);
          }
        }

        m_Scene->AddGameObject(obj);
        pendingEntities.push_back(
            PendingEntity{std::move(obj), parentUUID, std::move(childOrder)});
      }

      // Pass 2: Reconstruct all parent-child links regardless of YAML order
      for (const auto &pending : pendingEntities) {
        if (!pending.entity || pending.parentUUID == 0) {
          continue;
        }
        if (m_Scene->GetEntityByUUID(pending.parentUUID) != nullptr) {
          pending.entity->SetParent(pending.parentUUID);
        } else {
          ELYSIUM_CORE_WARN(
              "SceneSerializer: Entity '{}' [{}] references missing ParentUUID {}",
              pending.entity->name,
              static_cast<std::uint64_t>(pending.entity->GetUUID()),
              static_cast<std::uint64_t>(pending.parentUUID));
        }
      }

      // Restore explicit child ordering if specified
      for (const auto &pending : pendingEntities) {
        if (!pending.entity || pending.childOrder.empty()) {
          continue;
        }
        auto &handles = pending.entity->GetTransform().ChildrenHandles;
        if (handles.size() <= 1) {
          continue;
        }
        std::vector<UUID> ordered;
        ordered.reserve(handles.size());
        std::unordered_set<UUID> seen;
        for (const UUID &wanted : pending.childOrder) {
          if (std::find(handles.begin(), handles.end(), wanted) != handles.end() &&
              seen.insert(wanted).second) {
            ordered.push_back(wanted);
          }
        }
        for (const UUID &existing : handles) {
          if (seen.insert(existing).second) {
            ordered.push_back(existing);
          }
        }
        handles = std::move(ordered);
      }

      // Apply RootEntities ordering to root entries in m_Scene->objects
      if (!rootOrder.empty() && !m_Scene->objects.empty()) {
        std::unordered_map<UUID, std::shared_ptr<GameObject>> rootMap;
        std::vector<std::shared_ptr<GameObject>> nonRoots;
        for (const auto &obj : m_Scene->objects) {
          if (!obj) {
            continue;
          }
          if (obj->GetTransform().ParentHandle == 0) {
            rootMap[obj->GetUUID()] = obj;
          } else {
            nonRoots.push_back(obj);
          }
        }

        std::vector<std::shared_ptr<GameObject>> reordered;
        reordered.reserve(m_Scene->objects.size());
        std::unordered_set<UUID> placedRoots;
        for (const UUID &rootId : rootOrder) {
          auto it = rootMap.find(rootId);
          if (it != rootMap.end() && placedRoots.insert(rootId).second) {
            reordered.push_back(it->second);
          }
        }
        for (const auto &obj : m_Scene->objects) {
          if (obj && obj->GetTransform().ParentHandle == 0 &&
              placedRoots.insert(obj->GetUUID()).second) {
            reordered.push_back(obj);
          }
        }
        for (const auto &child : nonRoots) {
          reordered.push_back(child);
        }
        m_Scene->objects = std::move(reordered);
      }

      // Pass 3: Resolve world transforms & sync physics top-down
      std::function<void(GameObject &)> syncSubtree = [&](GameObject &entity) {
        entity.SyncTransform();
        const auto children = entity.GetTransform().ChildrenHandles;
        for (const auto &childUUID : children) {
          if (GameObject *child = m_Scene->GetEntityByUUID(childUUID)) {
            syncSubtree(*child);
          }
        }
      };

      for (const auto &obj : m_Scene->objects) {
        if (!obj) {
          continue;
        }
        obj->GetTransform().position = obj->position;
        obj->GetTransform().rotation = obj->rotation;
        obj->GetTransform().scale = obj->scale;
      }

      for (const auto &obj : m_Scene->objects) {
        if (obj && obj->GetTransform().ParentHandle == 0) {
          obj->GetTransform().UpdateWorldTransform(Mat4::Identity());
          syncSubtree(*obj);
        }
      }
    }
  } catch (const YAML::Exception &e) {
    ELYSIUM_CORE_ERROR("SceneSerializer: Failed reading scene YAML: {}",
                       e.what());
    return false;
  }

  return true;
}

} // namespace Elysium
