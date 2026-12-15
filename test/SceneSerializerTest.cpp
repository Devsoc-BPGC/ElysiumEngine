#include "AudioSourceComponent.hpp"
#include "CameraComponent.hpp"
#include "Collider.hpp"
#include "GameObject.hpp"
#include "Log.h"
#include "Project.hpp"
#include "Scene.hpp"
#include "SceneSerializer.hpp"
#include "SpriteRenderer.hpp"
#include "UUID.hpp"
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>

namespace {

int g_failures = 0;

void Check(bool ok, const char *what) {
  if (!ok) {
    std::cout << "FAILED: " << what << std::endl;
    ++g_failures;
  }
}

bool Near(float a, float b, float eps = 0.001f) {
  return std::abs(a - b) <= eps;
}

void TestYamlConvertersAndEmitters() {
  const sf::Vector2f vec(3.25f, -4.5f);
  const sf::Color col(12, 34, 56, 200);
  const sf::IntRect rect({10, 20}, {64, 128});
  const Elysium::UUID uuid(9876543210123456ULL);

  YAML::Emitter out;
  out << YAML::BeginMap;
  out << YAML::Key << "Vec" << YAML::Value << vec;
  out << YAML::Key << "Col" << YAML::Value << col;
  out << YAML::Key << "Rect" << YAML::Value << rect;
  out << YAML::Key << "UUID" << YAML::Value << uuid;
  out << YAML::EndMap;

  const YAML::Node parsed = YAML::Load(out.c_str());
  Check(parsed["Vec"].as<sf::Vector2f>() == vec, "YAML sf::Vector2f round-trip");
  Check(parsed["Col"].as<sf::Color>() == col, "YAML sf::Color round-trip");
  Check(parsed["Rect"].as<sf::IntRect>() == rect, "YAML sf::IntRect round-trip");
  Check(parsed["UUID"].as<Elysium::UUID>() == uuid, "YAML Elysium::UUID round-trip");
}

void TestFullSceneRoundTripAndDeterminism() {
  Scene scene;
  scene.name = "TestLevel";
  scene.physicsWorld.gravity = Vec3(0.0f, 9.81f, 0.0f);
  scene.physicsWorld.SetBoundaries(Vec3(12.0f, 8.0f, 0.0f), Vec3(6.0f, 4.0f, 0.0f), 0.15f);

  const Elysium::UUID parentId(10001ULL);
  const Elysium::UUID childId(10002ULL);
  const Elysium::UUID rootTwoId(10003ULL);

  auto parent = std::make_shared<GameObject>(parentId, "ParentBox");
  parent->active = true;
  parent->position = Vec3(10.0f, 5.0f, 0.0f);
  parent->rotation = Quat(Vec3(0.0f, 0.0f, 1.0f), 90.0f * PI / 180.0f);
  parent->scale = Vec3(2.0f, 2.0f, 1.0f);

  auto &sprite = parent->AddComponent<SpriteRenderer>();
  sprite.color = sf::Color(100, 150, 200, 255);
  sprite.size = {2.5f, 1.5f};
  sprite.isCircle = false;
  sprite.isTextured = true;
  sprite.textureHandle = 555666777ULL;
  sprite.LocalPositionOffset = Vec2(0.25f, -0.5f);
  sprite.LocalRotationOffset = 15.0f;
  sprite.LocalScaleOffset = Vec2(1.5f, 0.75f);
  sprite.Pivot = Vec2(0.25f, 0.75f);
  sprite.RegionName = "Idle_01";
  sprite.CustomRect = sf::IntRect({16, 32}, {48, 48});
  sprite.UseRegionPivot = false;

  auto &rbParent = parent->CreateRigidBody();
  rbParent.isStatic = true;
  rbParent.restitution = 0.4f;
  rbParent.friction = 0.8f;
  rbParent.AddColliders(Collider::CreateBox(Vec3(1.0f, 0.5f, 0.0f), 1.0f, Vec3(0.2f, -0.1f, 0.0f)));
  rbParent.mass = 0.0f;
  rbParent.inverseMass = 0.0f;

  scene.AddGameObject(parent);

  auto child = std::make_shared<GameObject>(childId, "ChildBall");
  child->active = false;
  child->position = Vec3(2.0f, 0.0f, 0.0f);
  auto &rbChild = child->CreateRigidBody();
  rbChild.isStatic = false;
  rbChild.restitution = 0.9f;
  rbChild.friction = 0.1f;
  rbChild.AddColliders(Collider::CreateSphere(0.75f, 2.0f, Vec3(0.1f, 0.2f, 0.0f)));
  rbChild.mass = 4.5f;
  rbChild.inverseMass = 1.0f / 4.5f;

  auto &audio = child->AddComponent<Elysium::AudioSourceComponent>();
  audio.filepath = "Audio/bounce.wav";
  audio.volume = 75.0f;
  audio.pitch = 1.25f;
  audio.playOnAwake = true;
  audio.loop = true;
  audio.isSpatial = true;
  audio.minDistance = 2.5f;
  audio.attenuation = 0.5f;

  scene.AddGameObject(child);
  child->SetParent(parentId);

  auto rootCam = std::make_shared<GameObject>(rootTwoId, "MainCamera");
  rootCam->position = Vec3(3.0f, 4.0f, 0.0f);
  auto &cam = rootCam->AddComponent<Elysium::CameraComponent>();
  cam.Primary = true;
  cam.FixedAspectRatio = true;
  cam.ClearColor = sf::Color(20, 30, 40, 255);
  cam.Camera.SetOrthographic(14.0f, -2.0f, 2.0f);
  cam.Camera.SetAspectRatio(16.0f / 9.0f);
  scene.AddGameObject(rootCam);

  Elysium::SceneSerializer serializer(scene);
  const std::string yaml1 = serializer.SerializeToString();
  const std::string yaml2 = serializer.SerializeToString();
  Check(!yaml1.empty(), "SerializeToString produces non-empty output");
  Check(yaml1 == yaml2, "SerializeToString is deterministic");

  const std::filesystem::path tempScenePath =
      std::filesystem::temp_directory_path() / "elysium_test_scene.elyscene";
  std::error_code ec;
  std::filesystem::remove(tempScenePath, ec);

  Check(serializer.Serialize(tempScenePath), "Serialize to .elyscene file succeeds");
  Check(std::filesystem::exists(tempScenePath), ".elyscene file created on disk");

  Scene loaded;
  Elysium::SceneSerializer loader(loaded);
  Check(loader.Deserialize(tempScenePath), "Deserialize from .elyscene file succeeds");
  std::filesystem::remove(tempScenePath, ec);

  Check(loaded.name == "TestLevel", "Scene name preserved");
  Check(Near(loaded.physicsWorld.gravity.y, 9.81f), "Gravity preserved");
  Check(Near(loaded.physicsWorld.boundaryCenter.x, 12.0f), "BoundaryCenter preserved");
  Check(Near(loaded.physicsWorld.boundaryRotation, 0.15f), "BoundaryRotation preserved");
  Check(loaded.objects.size() == 3, "All 3 entities restored");

  // Verify root entity ordering (ParentBox before MainCamera)
  std::vector<Elysium::UUID> loadedRoots;
  for (const auto &obj : loaded.objects) {
    if (obj && obj->GetTransform().ParentHandle == 0) {
      loadedRoots.push_back(obj->GetUUID());
    }
  }
  Check(loadedRoots.size() == 2 && loadedRoots[0] == parentId && loadedRoots[1] == rootTwoId,
        "Root entity ordering preserved");

  GameObject *loadedParent = loaded.GetEntityByUUID(parentId);
  GameObject *loadedChild = loaded.GetEntityByUUID(childId);
  GameObject *loadedCam = loaded.GetEntityByUUID(rootTwoId);
  Check(loadedParent != nullptr && loadedChild != nullptr && loadedCam != nullptr,
        "All entities resolvable by exact original UUID");

  if (loadedParent && loadedChild && loadedCam) {
    Check(loadedParent->active == true, "Parent active state preserved");
    Check(loadedChild->active == false, "Inactive child state preserved");
    Check(loadedChild->GetTransform().ParentHandle == parentId, "Child ParentHandle restored");
    Check(loadedParent->IsParentOf(childId), "Parent ChildrenHandles restored");

    // World position of child: parent at (10, 5), rot 90 deg, scale (2,2,1), child local (2,0,0) -> (10, 9, 0)
    Check(Near(loadedChild->GetWorldPosition().x, 10.0f, 0.01f) &&
              Near(loadedChild->GetWorldPosition().y, 9.0f, 0.01f),
          "Child world position resolved accurately through parent transform");
    Check(loadedChild->rigidBody &&
              Near(loadedChild->rigidBody->position.x, 10.0f, 0.01f) &&
              Near(loadedChild->rigidBody->position.y, 9.0f, 0.01f),
          "Child RigidBody world position synced with hierarchy");

    auto *loadedSprite = loadedParent->GetComponent<SpriteRenderer>();
    Check(loadedSprite != nullptr, "SpriteRenderer restored");
    if (loadedSprite) {
      Check(loadedSprite->color == sf::Color(100, 150, 200, 255), "Sprite color preserved");
      Check(loadedSprite->textureHandle == 555666777ULL, "Sprite TextureHandle preserved");
      Check(loadedSprite->RegionName == "Idle_01", "Sprite RegionName preserved");
      Check(loadedSprite->CustomRect == sf::IntRect({16, 32}, {48, 48}), "Sprite CustomRect preserved");
      Check(loadedSprite->UseRegionPivot == false, "Sprite UseRegionPivot preserved");
      Check(Near(loadedSprite->LocalRotationOffset, 15.0f), "Sprite LocalRotationOffset preserved");
      Check(Near(loadedSprite->Pivot.x, 0.25f) && Near(loadedSprite->Pivot.y, 0.75f),
            "Sprite Pivot preserved");
    }

    Check(loadedParent->rigidBody && loadedParent->rigidBody->isStatic, "Parent RigidBody BodyType Static preserved");
    Check(loadedParent->rigidBody && loadedParent->rigidBody->colliders.size() == 1 &&
              loadedParent->rigidBody->colliders[0].type == ColliderType::Box,
          "Parent Box collider preserved");

    Check(loadedChild->rigidBody && !loadedChild->rigidBody->isStatic, "Child RigidBody BodyType Dynamic preserved");
    Check(loadedChild->rigidBody && Near(loadedChild->rigidBody->mass, 4.5f), "Child RigidBody Mass preserved");
    Check(loadedChild->rigidBody && Near(loadedChild->rigidBody->restitution, 0.9f), "Child RigidBody Restitution preserved");
    Check(loadedChild->rigidBody && Near(loadedChild->rigidBody->friction, 0.1f), "Child RigidBody Friction preserved");
    Check(loadedChild->rigidBody && loadedChild->rigidBody->colliders.size() == 1 &&
              loadedChild->rigidBody->colliders[0].type == ColliderType::Sphere &&
              Near(loadedChild->rigidBody->colliders[0].radius, 0.75f) &&
              Near(loadedChild->rigidBody->colliders[0].offset.x, 0.1f),
          "Child Sphere collider dimensions and offset preserved");

    auto *loadedAudio = loadedChild->GetComponent<Elysium::AudioSourceComponent>();
    Check(loadedAudio && loadedAudio->filepath == "Audio/bounce.wav" &&
              Near(loadedAudio->volume, 75.0f) && loadedAudio->loop && loadedAudio->isSpatial,
          "AudioSourceComponent preserved");

    auto *loadedCamComp = loadedCam->GetComponent<Elysium::CameraComponent>();
    Check(loadedCamComp && loadedCamComp->Primary && loadedCamComp->FixedAspectRatio &&
              Near(loadedCamComp->Camera.GetOrthographicSize(), 14.0f) &&
              Near(loadedCamComp->Camera.GetAspectRatio(), 16.0f / 9.0f) &&
              loadedCamComp->ClearColor == sf::Color(20, 30, 40, 255),
          "CameraComponent preserved");
  }
}

void TestOutOfOrderHierarchyDeserialization() {
  const std::string outOfOrderYaml = R"(
Scene: OutOfOrder
Entities:
  - Entity: 300
    Name: GrandChild
    Active: true
    ParentUUID: 200
    TransformComponent:
      Position: [1, 0, 0]
      Rotation: [1, 0, 0, 0]
      Scale: [1, 1, 1]
  - Entity: 200
    Name: Child
    Active: true
    ParentUUID: 100
    TransformComponent:
      Position: [2, 3, 0]
      Rotation: [1, 0, 0, 0]
      Scale: [1, 1, 1]
  - Entity: 100
    Name: Root
    Active: true
    ParentUUID: 0
    TransformComponent:
      Position: [10, 20, 0]
      Rotation: [1, 0, 0, 0]
      Scale: [1, 1, 1]
)";

  Scene scene;
  Elysium::SceneSerializer serializer(scene);
  Check(serializer.DeserializeFromString(outOfOrderYaml),
        "Out-of-order YAML deserialized");

  GameObject *grandChild = scene.GetEntityByUUID(300);
  Check(grandChild != nullptr, "GrandChild resolved");
  if (grandChild) {
    Check(grandChild->GetTransform().ParentHandle == 200, "GrandChild linked to Child");
    Check(Near(grandChild->GetWorldPosition().x, 13.0f, 0.01f) &&
              Near(grandChild->GetWorldPosition().y, 23.0f, 0.01f),
          "GrandChild world position resolves accurately regardless of YAML node order");
  }
}

void TestPlayStopSnapshotAndSelectionRestore() {
  Scene scene;
  scene.name = "PlaySnapshotTest";
  scene.physicsWorld.gravity = Vec3(0.0f, 9.81f, 0.0f);

  const Elysium::UUID ballId(777ULL);
  auto ball = std::make_shared<GameObject>(ballId, "FallingBall");
  ball->position = Vec3(5.0f, 2.0f, 0.0f);
  auto &rb = ball->CreateRigidBody();
  rb.AddColliders(Collider::CreateSphere(0.5f, 1.0f));
  scene.AddGameObject(ball);

  // Snapshot before Play
  Elysium::SceneSerializer serializer(scene);
  const std::string snapshot = serializer.SerializeToString();
  Elysium::UUID selectedUUID = ball->GetUUID();

  // Simulate physics + spawn runtime object
  auto runtimeSpawn = std::make_shared<GameObject>("RuntimeBullet");
  scene.AddGameObject(runtimeSpawn);
  for (int i = 0; i < 30; ++i) {
    scene.Update(1.0f / 60.0f);
  }
  Check(ball->position.y > 2.5f, "Ball moved during simulated Play mode");
  Check(scene.objects.size() == 2, "Runtime spawn present during Play mode");

  // Stop Play mode: restore snapshot & re-resolve selection by UUID
  Check(serializer.DeserializeFromString(snapshot), "Snapshot deserialized on Stop");
  std::shared_ptr<GameObject> restoredSelection;
  if (auto it = scene.m_EntityMap.find(selectedUUID); it != scene.m_EntityMap.end()) {
    restoredSelection = it->second;
  }

  Check(scene.objects.size() == 1, "Runtime spawn reverted on Stop");
  Check(restoredSelection != nullptr && restoredSelection->GetUUID() == ballId,
        "Editor selection re-resolved by UUID");
  if (restoredSelection) {
    Check(Near(restoredSelection->position.y, 2.0f, 0.001f),
          "Physics movement reverted to pre-play position");
  }
}

void TestProjectStartScenePersistence() {
  const std::filesystem::path projDir =
      std::filesystem::temp_directory_path() / "elysium_startscene_test_proj";
  std::error_code ec;
  std::filesystem::remove_all(projDir, ec);

  auto project = Elysium::Project::NewProject(projDir, "StartSceneGame");
  Check(project != nullptr, "NewProject created for StartScene test");
  if (!project) {
    return;
  }

  const std::filesystem::path levelPath =
      project->GetAssetDirectory() / "Scenes" / "Level1.elyscene";
  {
    Scene level;
    level.name = "Level1";
    auto hero = std::make_shared<GameObject>(Elysium::UUID(4242ULL), "Hero");
    hero->position = Vec3(4.0f, 5.0f, 0.0f);
    level.AddGameObject(hero);

    Elysium::SceneSerializer serializer(level);
    Check(serializer.Serialize(levelPath), "Saved Level1.elyscene");
  }

  Check(project->SetStartScene(levelPath, true), "SetStartScene persisted to .elyproj");
  Check(project->GetConfig().StartScenePath == "Scenes/Level1.elyscene",
        "StartScenePath stored relative to Assets directory");

  const std::filesystem::path projFile = projDir / "StartSceneGame.elyproj";
  Elysium::Project::SetActive(nullptr);
  auto reloaded = Elysium::Project::LoadProject(projFile);
  Check(reloaded != nullptr, "Reloaded project from .elyproj");
  if (reloaded) {
    Scene autoLoadedScene;
    Check(reloaded->LoadStartScene(autoLoadedScene), "LoadStartScene loaded Level1");
    Check(autoLoadedScene.name == "Level1", "Auto-loaded StartScene name matches");
    GameObject *hero = autoLoadedScene.GetEntityByUUID(Elysium::UUID(4242ULL));
    Check(hero != nullptr && hero->name == "Hero", "Auto-loaded StartScene entity restored");
  }

  Elysium::Project::SetActive(nullptr);
  std::filesystem::remove_all(projDir, ec);
}

void TestInvalidYamlHandling() {
  Scene scene;
  auto obj = std::make_shared<GameObject>(Elysium::UUID(111ULL), "Survivor");
  scene.AddGameObject(obj);

  Elysium::SceneSerializer serializer(scene);
  Check(!serializer.DeserializeFromString("NotAScene: true"), "Rejects YAML missing Scene key");
  Check(!serializer.DeserializeFromString("Scene: [broken: yaml: :"), "Rejects malformed YAML");
  Check(scene.GetEntityByUUID(Elysium::UUID(111ULL)) != nullptr,
        "Existing scene preserved when deserialization fails");
}

} // namespace

int main() {
  Elysium::Log::Init();

  TestYamlConvertersAndEmitters();
  TestFullSceneRoundTripAndDeterminism();
  TestOutOfOrderHierarchyDeserialization();
  TestPlayStopSnapshotAndSelectionRestore();
  TestProjectStartScenePersistence();
  TestInvalidYamlHandling();

  if (g_failures > 0) {
    std::cout << g_failures << " check(s) failed" << std::endl;
    return 1;
  }
  std::cout << "All SceneSerializerTest assertions PASSED successfully!" << std::endl;
  return 0;
}
