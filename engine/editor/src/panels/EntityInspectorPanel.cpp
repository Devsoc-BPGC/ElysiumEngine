#include "elypch.hpp"
#include "panels/EntityInspectorPanel.hpp"
#include "AssetManager.hpp"
#include "AssetPickerModal.hpp"
#include "AudioSourceComponent.hpp"
#include "CameraComponent.hpp"
#include "Collider.hpp"
#include "Command.hpp"
#include "FileDialog.hpp"
#include "Project.hpp"
#include "SpriteRenderer.hpp"
#include <cstring>
#include <imgui-SFML.h>

namespace Elysium {

static constexpr float PI_VAL = 3.14159265358979323846f;

EntityInspectorPanel::EntityInspectorPanel()
    : EditorPanel("Entity Inspector") {}

void EntityInspectorPanel::OnImGuiRender(EditorContext &context, Scene &scene,
                                         SimpleRenderer &renderer) {
  (void)renderer;

  if (ImGui::Begin("Entity Inspector", &isOpen)) {
    if (!context.selectedEntity) {
      ImGui::Spacing();
      ImGui::TextDisabled("No Entity Selected.");
      ImGui::TextWrapped("Select an entity from the Scene Hierarchy to view "
                         "and edit its components.");
      ImGui::End();
      return;
    }

    auto &entity = *context.selectedEntity;

    // Entity Header Info
    char nameBuffer[256];
    std::strncpy(nameBuffer, entity.name.c_str(), sizeof(nameBuffer) - 1);
    nameBuffer[sizeof(nameBuffer) - 1] = '\0';
    if (ImGui::InputText("Entity Name", nameBuffer, sizeof(nameBuffer))) {
      entity.name = nameBuffer;
    }
    if (ImGui::IsItemActivated()) {
      m_dragStartString = entity.name;
    }
    if (ImGui::IsItemDeactivatedAfterEdit() && m_dragStartString != entity.name) {
      std::string oldName = m_dragStartString;
      std::string newName = entity.name;
      context.history.PushExecutedCommand(std::make_unique<PropertyChangeCommand<std::string>>(
          scene, entity.GetUUID(), oldName, newName,
          [](GameObject &g, const std::string &val) { g.name = val; },
          "Rename Entity"));
    }

    ImGui::SameLine();
    bool active = entity.active;
    if (ImGui::Checkbox("Active", &active)) {
      entity.active = active;
      context.history.PushExecutedCommand(std::make_unique<PropertyChangeCommand<bool>>(
          scene, entity.GetUUID(), !active, active,
          [](GameObject &g, const bool &val) { g.active = val; },
          active ? "Activate Entity" : "Deactivate Entity"));
    }

    ImGui::TextDisabled("Entity ID: %llu",
                        static_cast<unsigned long long>(static_cast<uint64_t>(entity.GetUUID())));
    ImGui::Separator();

    // 1. Transform Component
    DrawTransformComponent(context, entity);

    // 2. RigidBody2D Component
    DrawRigidBodyComponent(context, scene, entity);

    // 3. Collider2D Component
    DrawCollidersComponent(context, entity);

    // 4. SpriteRenderer Component
    DrawSpriteRendererComponent(context, entity);

    // 5. AudioSource Component
    DrawAudioSourceComponent(context, entity);

    // 6. Camera Component
    DrawCameraComponent(context, scene, entity);

    // 7. Custom Components
    DrawCustomComponents(context, entity);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Add Component Button
    if (ImGui::Button("+ Add Component", ImVec2(-1.0f, 0.0f))) {
      ImGui::OpenPopup("AddComponentPopup");
    }

    if (ImGui::BeginPopup("AddComponentPopup")) {
      if (!entity.rigidBody && ImGui::MenuItem("RigidBody2D")) {
        auto &rb = entity.CreateRigidBody();
        scene.physicsWorld.AddBody(&rb);
        ELYSIUM_INFO("Added RigidBody2D to entity: {}", entity.name);
      }

      if (entity.rigidBody && ImGui::MenuItem("Sphere Collider")) {
        entity.rigidBody->AddColliders(Collider::CreateSphere(0.5f, 1.0f));
        ELYSIUM_INFO("Added Sphere Collider to entity: {}", entity.name);
      }

      if (entity.rigidBody && ImGui::MenuItem("Box Collider")) {
        entity.rigidBody->AddColliders(
            Collider::CreateBox(Vec3(0.5f, 0.5f, 0.0f), 1.0f));
        ELYSIUM_INFO("Added Box Collider to entity: {}", entity.name);
      }

      if (!entity.GetComponent<SpriteRenderer>() &&
          ImGui::MenuItem("Sprite Renderer")) {
        entity.AddComponent<SpriteRenderer>(sf::Color(255, 100, 100),
                                            sf::Vector2f(1.0f, 1.0f));
        ELYSIUM_INFO("Added SpriteRenderer to entity: {}", entity.name);
      }

      if (!entity.GetComponent<AudioSourceComponent>() &&
          ImGui::MenuItem("Audio Source")) {
        entity.AddComponent<AudioSourceComponent>();
        ELYSIUM_INFO("Added AudioSourceComponent to entity: {}", entity.name);
      }

      if (!entity.GetComponent<CameraComponent>() &&
          ImGui::MenuItem("Camera")) {
        entity.AddComponent<CameraComponent>();
        ELYSIUM_INFO("Added CameraComponent to entity: {}", entity.name);
      }

      ImGui::EndPopup();
    }
  }
  ImGui::End();
}

void EntityInspectorPanel::DrawTransformComponent(EditorContext &context,
                                                  GameObject &entity) {
  if (ImGui::CollapsingHeader("Transform", ImGuiTreeNodeFlags_DefaultOpen)) {
    bool changed = false;

    // Position (meters)
    float pos[3] = {entity.position.x, entity.position.y, entity.position.z};
    if (ImGui::DragFloat3("Position (m)", pos, 0.05f)) {
      entity.position = Vec3(pos[0], pos[1], pos[2]);
      changed = true;
    }
    if (ImGui::IsItemActivated()) {
      m_dragStartPos = entity.position;
    }
    if (ImGui::IsItemDeactivatedAfterEdit() && m_dragStartPos != entity.position) {
      if (entity.GetScene()) {
        context.history.PushExecutedCommand(std::make_unique<TransformCommand>(
            *entity.GetScene(), entity.GetUUID(),
            m_dragStartPos, entity.rotation, entity.scale,
            entity.position, entity.rotation, entity.scale,
            "Change Position " + entity.name));
      }
    }

    // Rotation (degrees around Z axis in 2D)
    Quat q = entity.rotation;
    float angleDeg = 2.0f * std::atan2(q.z, q.w) * 180.0f / PI_VAL;
    if (ImGui::DragFloat("Rotation (deg)", &angleDeg, 1.0f, -360.0f, 360.0f)) {
      float rad = angleDeg * PI_VAL / 180.0f;
      entity.rotation = Quat(Vec3(0, 0, 1), rad);
      changed = true;
    }
    if (ImGui::IsItemActivated()) {
      m_dragStartRot = entity.rotation;
    }
    if (ImGui::IsItemDeactivatedAfterEdit() && m_dragStartRot != entity.rotation) {
      if (entity.GetScene()) {
        context.history.PushExecutedCommand(std::make_unique<TransformCommand>(
            *entity.GetScene(), entity.GetUUID(),
            entity.position, m_dragStartRot, entity.scale,
            entity.position, entity.rotation, entity.scale,
            "Change Rotation " + entity.name));
      }
    }

    // Scale
    float scale[3] = {entity.scale.x, entity.scale.y, entity.scale.z};
    if (ImGui::DragFloat3("Scale", scale, 0.05f, 0.01f, 100.0f)) {
      entity.scale = Vec3(scale[0], scale[1], scale[2]);
      changed = true;
    }
    if (ImGui::IsItemActivated()) {
      m_dragStartScale = entity.scale;
    }
    if (ImGui::IsItemDeactivatedAfterEdit() && m_dragStartScale != entity.scale) {
      if (entity.GetScene()) {
        context.history.PushExecutedCommand(std::make_unique<TransformCommand>(
            *entity.GetScene(), entity.GetUUID(),
            entity.position, entity.rotation, m_dragStartScale,
            entity.position, entity.rotation, entity.scale,
            "Change Scale " + entity.name));
      }
    }

    // Immediately synchronize physics state with the transform changes
    if (changed) {
      entity.SyncTransform();
    }
  }
}

void EntityInspectorPanel::DrawRigidBodyComponent(EditorContext &context,
                                                  Scene &scene,
                                                  GameObject &entity) {
  if (!entity.rigidBody)
    return;

  auto &body = entity.rigidBody;

  if (ImGui::CollapsingHeader("RigidBody2D", ImGuiTreeNodeFlags_DefaultOpen)) {
    // Body Type
    bool isStatic = body->isStatic;
    if (ImGui::Checkbox("Is Static", &isStatic)) {
      bool oldStatic = body->isStatic;
      body->isStatic = isStatic;
      if (isStatic) {
        body->mass = 0.0f;
        body->inverseMass = 0.0f;
        body->linearVelocity = Vec3(0, 0, 0);
        body->angularVelocity = Vec3(0, 0, 0);
      } else {
        body->RecalculateMassProperties();
        if (body->mass <= 0.0f) {
          body->mass = 1.0f;
          body->inverseMass = 1.0f;
        }
      }
      context.history.PushExecutedCommand(std::make_unique<PropertyChangeCommand<bool>>(
          scene, entity.GetUUID(), oldStatic, isStatic,
          [](GameObject &g, const bool &val) {
            if (!g.rigidBody) return;
            g.rigidBody->isStatic = val;
            if (val) {
              g.rigidBody->mass = 0.0f;
              g.rigidBody->inverseMass = 0.0f;
              g.rigidBody->linearVelocity = Vec3(0, 0, 0);
              g.rigidBody->angularVelocity = Vec3(0, 0, 0);
            } else {
              g.rigidBody->RecalculateMassProperties();
              if (g.rigidBody->mass <= 0.0f) {
                g.rigidBody->mass = 1.0f;
                g.rigidBody->inverseMass = 1.0f;
              }
            }
          },
          "Toggle RigidBody Static"));
    }

    if (!body->isStatic) {
      // Mass
      if (ImGui::DragFloat("Mass (kg)", &body->mass, 0.1f, 0.01f, 5000.0f)) {
        if (body->mass > 0.0f) {
          body->inverseMass = 1.0f / body->mass;
        }
      }
      if (ImGui::IsItemActivated()) {
        m_dragStartFloat = body->mass;
      }
      if (ImGui::IsItemDeactivatedAfterEdit() && m_dragStartFloat != body->mass) {
        float oldMass = m_dragStartFloat;
        float newMass = body->mass;
        context.history.PushExecutedCommand(std::make_unique<PropertyChangeCommand<float>>(
            scene, entity.GetUUID(), oldMass, newMass,
            [](GameObject &g, const float &val) {
              if (!g.rigidBody) return;
              g.rigidBody->mass = val;
              g.rigidBody->inverseMass = (val > 0.0f) ? (1.0f / val) : 0.0f;
            },
            "Change Mass"));
      }

      // Linear Velocity
      float vel[2] = {body->linearVelocity.x, body->linearVelocity.y};
      if (ImGui::DragFloat2("Linear Velocity (m/s)", vel, 0.1f)) {
        body->linearVelocity.x = vel[0];
        body->linearVelocity.y = vel[1];
      }
      if (ImGui::IsItemActivated()) {
        m_dragStartVec3 = body->linearVelocity;
      }
      if (ImGui::IsItemDeactivatedAfterEdit() &&
          (m_dragStartVec3.x != body->linearVelocity.x || m_dragStartVec3.y != body->linearVelocity.y)) {
        Vec3 oldVel = m_dragStartVec3;
        Vec3 newVel = body->linearVelocity;
        context.history.PushExecutedCommand(std::make_unique<PropertyChangeCommand<Vec3>>(
            scene, entity.GetUUID(), oldVel, newVel,
            [](GameObject &g, const Vec3 &val) {
              if (g.rigidBody) g.rigidBody->linearVelocity = val;
            },
            "Change Linear Velocity"));
      }

      // Angular Velocity
      float angVel = body->angularVelocity.z;
      if (ImGui::DragFloat("Angular Velocity (rad/s)", &angVel, 0.1f)) {
        body->angularVelocity.z = angVel;
      }
    }

    // Physics Material Properties
    ImGui::SliderFloat("Restitution", &body->restitution, 0.0f, 1.0f, "%.2f");
    if (ImGui::IsItemActivated()) {
      m_dragStartFloat = body->restitution;
    }
    if (ImGui::IsItemDeactivatedAfterEdit() && m_dragStartFloat != body->restitution) {
      float oldRest = m_dragStartFloat;
      float newRest = body->restitution;
      context.history.PushExecutedCommand(std::make_unique<PropertyChangeCommand<float>>(
          scene, entity.GetUUID(), oldRest, newRest,
          [](GameObject &g, const float &val) {
            if (g.rigidBody) g.rigidBody->restitution = val;
          },
          "Change Restitution"));
    }

    ImGui::SliderFloat("Friction", &body->friction, 0.0f, 1.0f, "%.2f");
    if (ImGui::IsItemActivated()) {
      m_dragStartFloat = body->friction;
    }
    if (ImGui::IsItemDeactivatedAfterEdit() && m_dragStartFloat != body->friction) {
      float oldFric = m_dragStartFloat;
      float newFric = body->friction;
      context.history.PushExecutedCommand(std::make_unique<PropertyChangeCommand<float>>(
          scene, entity.GetUUID(), oldFric, newFric,
          [](GameObject &g, const float &val) {
            if (g.rigidBody) g.rigidBody->friction = val;
          },
          "Change Friction"));
    }

    // Remove RigidBody Button
    if (ImGui::Button("Remove RigidBody", ImVec2(-1.0f, 0.0f))) {
      scene.physicsWorld.RemoveBody(body.get());
      entity.rigidBody.reset();
      ELYSIUM_INFO("Removed RigidBody from entity: {}", entity.name);
    }
  }
}

void EntityInspectorPanel::DrawCollidersComponent(EditorContext &context,
                                                  GameObject &entity) {
  (void)context;
  if (!entity.rigidBody)
    return;

  if (ImGui::CollapsingHeader("Colliders", ImGuiTreeNodeFlags_DefaultOpen)) {
    auto &colliders = entity.rigidBody->colliders;
    if (colliders.empty()) {
      ImGui::TextDisabled("No Colliders Attached.");
      return;
    }

    int colliderToDelete = -1;
    bool propertiesChanged = false;

    for (size_t i = 0; i < colliders.size(); ++i) {
      auto &col = colliders[i];
      ImGui::PushID(static_cast<int>(i));

      ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.2f, 0.2f, 1.0f));
      ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                            ImVec4(1.0f, 0.3f, 0.3f, 1.0f));
      ImGui::PushStyleColor(ImGuiCol_ButtonActive,
                            ImVec4(0.6f, 0.1f, 0.1f, 1.0f));
      if (ImGui::SmallButton("X")) {
        colliderToDelete = static_cast<int>(i);
      }
      ImGui::PopStyleColor(3);

      ImGui::SameLine();
      if (col.type == ColliderType::Sphere) {
        ImGui::Text("Sphere Collider #%zu", i + 1);
        if (ImGui::DragFloat("Radius (m)", &col.radius, 0.02f, 0.01f, 50.0f)) {
          col.RecalculateProperties();
          propertiesChanged = true;
        }
      } else if (col.type == ColliderType::Box) {
        ImGui::Text("Box Collider #%zu", i + 1);
        float ext[2] = {col.halfExtents.x, col.halfExtents.y};
        if (ImGui::DragFloat2("Half Extents (m)", ext, 0.02f, 0.01f, 50.0f)) {
          col.halfExtents.x = ext[0];
          col.halfExtents.y = ext[1];
          col.RecalculateProperties();
          propertiesChanged = true;
        }
      }

      // Local Offset (x, y)
      float offset[2] = {col.offset.x, col.offset.y};
      if (ImGui::DragFloat2("Offset (m)", offset, 0.02f)) {
        col.SetOffset(Vec2(offset[0], offset[1]));
        propertiesChanged = true;
      }

      ImGui::PopID();
      ImGui::Separator();
    }

    if (colliderToDelete >= 0) {
      entity.rigidBody->RemoveCollider(static_cast<size_t>(colliderToDelete));
      ELYSIUM_INFO("Removed Collider #{} from entity: {}", colliderToDelete + 1,
                   entity.name);
    } else if (propertiesChanged) {
      entity.rigidBody->RecalculateMassProperties();
    }
  }
}

void EntityInspectorPanel::DrawSpriteRendererComponent(EditorContext &context,
                                                       GameObject &entity) {
  auto *sprite = entity.GetComponent<SpriteRenderer>();
  if (!sprite)
    return;

  if (ImGui::CollapsingHeader("Sprite Renderer",
                              ImGuiTreeNodeFlags_DefaultOpen)) {
    // Transform Offsets
    if (ImGui::TreeNodeEx("Transform Offsets", ImGuiTreeNodeFlags_DefaultOpen)) {
      float posOffset[2] = {sprite->LocalPositionOffset.x, sprite->LocalPositionOffset.y};
      if (ImGui::DragFloat2("Position Offset", posOffset, 0.02f)) {
        sprite->LocalPositionOffset = Vec2(posOffset[0], posOffset[1]);
      }

      ImGui::DragFloat("Rotation Offset", &sprite->LocalRotationOffset, 1.0f, -360.0f, 360.0f, "%.1f deg");

      float scaleOffset[2] = {sprite->LocalScaleOffset.x, sprite->LocalScaleOffset.y};
      if (ImGui::DragFloat2("Scale Offset", scaleOffset, 0.02f, 0.01f, 100.0f)) {
        sprite->LocalScaleOffset = Vec2(scaleOffset[0], scaleOffset[1]);
      }

      float pivotAnchor[2] = {sprite->Pivot.x, sprite->Pivot.y};
      if (ImGui::DragFloat2("Pivot Anchor", pivotAnchor, 0.01f, 0.0f, 1.0f, "%.2f")) {
        sprite->Pivot = Vec2(pivotAnchor[0], pivotAnchor[1]);
      }

      ImGui::TreePop();
      ImGui::Separator();
    }

    // Shape toggle
    const char *shapes[] = {"Box / Rectangle", "Circle / Sphere"};
    int currentShape = sprite->isCircle ? 1 : 0;
    if (ImGui::Combo("Shape", &currentShape, shapes, 2)) {
      sprite->isCircle = (currentShape == 1);
    }

    if (sprite->isCircle) {
      ImGui::DragFloat("Radius (m)", &sprite->radius, 0.02f, 0.01f, 50.0f);
    } else {
      float sz[2] = {sprite->size.x, sprite->size.y};
      if (ImGui::DragFloat2("Size (m)", sz, 0.02f, 0.01f, 50.0f)) {
        sprite->size.x = sz[0];
        sprite->size.y = sz[1];
      }
    }

    // Color picker
    float color[4] = {
        sprite->color.r / 255.0f,
        sprite->color.g / 255.0f,
        sprite->color.b / 255.0f,
        sprite->color.a / 255.0f,
    };
    if (ImGui::ColorEdit4("Tint Color", color)) {
      sprite->color = sf::Color(static_cast<uint8_t>(color[0] * 255.0f),
                                static_cast<uint8_t>(color[1] * 255.0f),
                                static_cast<uint8_t>(color[2] * 255.0f),
                                static_cast<uint8_t>(color[3] * 255.0f));
    }

    // Helper struct & lambda to assign and synchronize texture + region on sprite renderer with undo/redo
    struct SpriteTextureAssignment {
      AssetHandle handle = 0;
      std::string regionName;
    };

    auto applyTextureState = [](GameObject &g, const SpriteTextureAssignment &state) {
      auto *s = g.GetComponent<SpriteRenderer>();
      if (!s)
        return;

      s->SetTextureHandle(state.handle);
      s->RegionName = state.regionName;
      if (static_cast<uint64_t>(state.handle) != 0) {
        auto loadedTex = AssetManager::Get().Load<sf::Texture>(state.handle);
        if (loadedTex) {
          s->texture = std::make_shared<const Texture>(*loadedTex);
          s->isTextured = true;
        }
      } else {
        s->texture = nullptr;
        s->isTextured = false;
      }
    };

    auto applyTexture = [&](AssetHandle newHandle, const std::filesystem::path &debugPath = "") {
      AssetHandle oldHandle = sprite->textureHandle;
      if (oldHandle == newHandle)
        return;

      std::string nextRegion = sprite->RegionName;
      if (static_cast<uint64_t>(newHandle) == 0) {
        nextRegion.clear();
      } else if (!nextRegion.empty()) {
        const auto &newTexMeta = AssetManager::Get().GetTextureMetadata(newHandle);
        if (!newTexMeta.FindRegion(nextRegion)) {
          nextRegion.clear();
        }
      }

      SpriteTextureAssignment oldState{oldHandle, sprite->RegionName};
      SpriteTextureAssignment newState{newHandle, nextRegion};

      if (entity.GetScene() && !context.history.IsLocked()) {
        context.history.ExecuteCommand(
            std::make_unique<PropertyChangeCommand<SpriteTextureAssignment>>(
                *entity.GetScene(), entity.GetUUID(), oldState, newState,
                applyTextureState,
                (static_cast<uint64_t>(newHandle) != 0) ? "Assign Texture" : "Clear Texture"));
      } else {
        applyTextureState(entity, newState);
      }

      if (!debugPath.empty()) {
        ELYSIUM_INFO("Assigned texture '{0}' to entity '{1}'", debugPath.string(), entity.name);
      }
    };

    auto acceptTextureDragDrop = [&]() {
      if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload *texPayload =
                ImGui::AcceptDragDropPayload(AssetPayloads::TEXTURE)) {
          if (texPayload->Data && texPayload->DataSize == static_cast<int>(sizeof(uint64_t))) {
            uint64_t droppedHandle = *reinterpret_cast<const uint64_t *>(texPayload->Data);
            const auto &meta = AssetManager::Get().GetMetadata(droppedHandle);
            applyTexture(droppedHandle, meta.filePath);
          }
        } else if (const ImGuiPayload *payload =
                       ImGui::AcceptDragDropPayload(AssetPayloads::GENERIC)) {
          if (payload->Data && payload->DataSize > static_cast<int>(sizeof(uint64_t))) {
            const wchar_t *path = reinterpret_cast<const wchar_t *>(payload->Data);
            std::filesystem::path texturePath(path);
            if (AssetManager::IsTextureFile(texturePath)) {
              AssetHandle handle = AssetManager::GetOrCreateAssetHandle(texturePath);
              applyTexture(handle, texturePath);
            }
          } else if (payload->Data && payload->DataSize == static_cast<int>(sizeof(uint64_t))) {
            uint64_t droppedHandle = *reinterpret_cast<const uint64_t *>(payload->Data);
            const auto &meta = AssetManager::Get().GetMetadata(droppedHandle);
            applyTexture(droppedHandle, meta.filePath);
          }
        }
        ImGui::EndDragDropTarget();
      }
    };

    // Ensure texture is loaded if a handle exists but texture is not yet cached on the sprite
    if (sprite->textureHandle != 0 && !sprite->texture) {
      auto loadedTex = AssetManager::Get().Load<sf::Texture>(sprite->textureHandle);
      if (loadedTex) {
        sprite->texture = std::make_shared<const Texture>(*loadedTex);
        sprite->isTextured = true;
      }
    }

    // Texture slot with Thumbnail Preview, In-Editor Asset Picker, and Sprite Editor launcher
    ImGui::Spacing();
    ImGui::Text("Texture Slot:");

    std::shared_ptr<sf::Texture> sfmlTexture = nullptr;
    std::string textureLabel = "[ None (Texture2D) ]";
    if (sprite->textureHandle != 0) {
      const auto &meta = AssetManager::Get().GetMetadata(sprite->textureHandle);
      if (static_cast<uint64_t>(meta.handle) != 0) {
        textureLabel = meta.filePath.filename().string() + " (" +
                       std::to_string(static_cast<uint64_t>(sprite->textureHandle)) + ")";
      } else {
        textureLabel = "Handle: " + std::to_string(static_cast<uint64_t>(sprite->textureHandle));
      }
      sfmlTexture = AssetManager::Get().Load<sf::Texture>(sprite->textureHandle);
    }

    bool openAssetPicker = false;
    const float spriteEditorBtnWidth = 112.0f;
    const float clearBtnWidth = 24.0f;
    const float itemSpacingX = ImGui::GetStyle().ItemSpacing.x;
    const float thumbButtonWidth = sfmlTexture
                                       ? (32.0f + ImGui::GetStyle().FramePadding.x * 2.0f + itemSpacingX)
                                       : 0.0f;
    float slotWidth = ImGui::GetContentRegionAvail().x - thumbButtonWidth -
                      clearBtnWidth - spriteEditorBtnWidth - itemSpacingX * 2.0f;
    if (slotWidth < 60.0f) {
      slotWidth = 60.0f;
    }

    if (sfmlTexture) {
      ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.16f, 0.20f, 1.0f));
      ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.32f, 0.45f, 1.0f));
      ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.30f, 0.40f, 0.58f, 1.0f));

      bool clickedThumb = false;
      if (!sprite->RegionName.empty()) {
        const auto &texMeta = AssetManager::Get().GetTextureMetadata(sprite->textureHandle);
        if (const auto *region = texMeta.FindRegion(sprite->RegionName);
            region && region->Rect.size.x > 0 && region->Rect.size.y > 0) {
          sf::Sprite previewSprite(*sfmlTexture);
          previewSprite.setTextureRect(region->Rect);
          clickedThumb = ImGui::ImageButton("##TextureThumb", previewSprite,
                                            sf::Vector2f(32.0f, 32.0f));
        } else {
          clickedThumb = ImGui::ImageButton("##TextureThumb", *sfmlTexture,
                                            sf::Vector2f(32.0f, 32.0f));
        }
      } else {
        clickedThumb = ImGui::ImageButton("##TextureThumb", *sfmlTexture,
                                          sf::Vector2f(32.0f, 32.0f));
      }
      if (clickedThumb) {
        openAssetPicker = true;
      }
      ImGui::PopStyleColor(3);
      acceptTextureDragDrop();

      ImGui::SameLine();
      ImVec2 slotSize(slotWidth, 32.0f);
      ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.16f, 0.20f, 1.0f));
      if (ImGui::Button(textureLabel.c_str(), slotSize)) {
        openAssetPicker = true;
      }
      ImGui::PopStyleColor();
    } else {
      ImVec2 slotSize(slotWidth, 32.0f);
      ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.16f, 0.20f, 1.0f));
      ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.32f, 0.45f, 1.0f));
      if (ImGui::Button(textureLabel.c_str(), slotSize)) {
        openAssetPicker = true;
      }
      ImGui::PopStyleColor(2);
    }

    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("Click to open Asset Picker or drag-and-drop from Content Browser");
    }

    // Drag-and-Drop Target for Texture
    acceptTextureDragDrop();

    // Asset Picker Modal Trigger
    if (openAssetPicker) {
      UUID entityUUID = entity.GetUUID();
      Scene *scene = entity.GetScene();
      AssetPickerModal::Open(
          "Select Texture", AssetType::Texture, sprite->textureHandle,
          [entityUUID, scene, &context, applyTextureState](AssetHandle handle,
                                                           const std::filesystem::path &path) {
            if (!scene)
              return;
            GameObject *target = scene->GetEntityByUUID(entityUUID);
            if (!target)
              return;
            auto *sp = target->GetComponent<SpriteRenderer>();
            if (!sp)
              return;

            AssetHandle oldHandle = sp->textureHandle;
            if (oldHandle == handle)
              return;

            std::string nextRegion = sp->RegionName;
            if (static_cast<uint64_t>(handle) == 0) {
              nextRegion.clear();
            } else if (!nextRegion.empty()) {
              const auto &newTexMeta = AssetManager::Get().GetTextureMetadata(handle);
              if (!newTexMeta.FindRegion(nextRegion)) {
                nextRegion.clear();
              }
            }

            SpriteTextureAssignment oldState{oldHandle, sp->RegionName};
            SpriteTextureAssignment newState{handle, nextRegion};

            if (!context.history.IsLocked()) {
              context.history.ExecuteCommand(
                  std::make_unique<PropertyChangeCommand<SpriteTextureAssignment>>(
                      *scene, entityUUID, oldState, newState,
                      applyTextureState,
                      (static_cast<uint64_t>(handle) != 0) ? "Assign Texture" : "Clear Texture"));
            } else {
              applyTextureState(*target, newState);
            }

            if (!path.empty()) {
              ELYSIUM_INFO("Assigned texture '{0}' to entity '{1}'", path.string(), target->name);
            }
          });
    }

    ImGui::SameLine();
    if (ImGui::Button("X##ClearTex", ImVec2(clearBtnWidth, 32.0f))) {
      applyTexture(0);
    }
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("Clear assigned texture");
    }

    ImGui::SameLine();
    const bool hasAssignedTexture = (sprite->textureHandle != 0);
    if (!hasAssignedTexture) {
      ImGui::BeginDisabled();
    }
    if (ImGui::Button("Sprite Editor...", ImVec2(spriteEditorBtnWidth, 32.0f))) {
      context.spriteEditorTargetHandle = static_cast<uint64_t>(sprite->textureHandle);
      context.openSpriteEditorRequested = true;
      if (context.onOpenSpriteEditor) {
        context.onOpenSpriteEditor(context.spriteEditorTargetHandle);
      }
      ELYSIUM_INFO("EntityInspector: Opening Sprite Editor for texture handle {}",
                   context.spriteEditorTargetHandle);
    }
    if (!hasAssignedTexture) {
      ImGui::EndDisabled();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ImGui::SetTooltip(hasAssignedTexture
                            ? "Launch Sprite Editor for this texture"
                            : "Assign a texture to open the Sprite Editor");
    }

    // Sub-Region Selector & Texture Filtering Metadata
    if (hasAssignedTexture) {
      TextureMetadata &texMeta = AssetManager::Get().GetTextureMetadata(sprite->textureHandle);

      if (texMeta.HasRegions()) {
        std::string previewLabel = "Full Texture";
        if (!sprite->RegionName.empty()) {
          if (texMeta.FindRegion(sprite->RegionName)) {
            previewLabel = sprite->RegionName;
          } else {
            previewLabel = sprite->RegionName + " (Missing)";
          }
        }

        auto computeAspectThumbSize = [](int w, int h, float maxBox) -> sf::Vector2f {
          if (w <= 0 || h <= 0) {
            return {maxBox, maxBox};
          }
          float fw = static_cast<float>(w);
          float fh = static_cast<float>(h);
          float scale = maxBox / std::max(fw, fh);
          return {std::max(1.0f, fw * scale), std::max(1.0f, fh * scale)};
        };

        auto applyRegionSelection = [&](const std::string &newRegionName) {
          std::string oldRegionName = sprite->RegionName;
          if (oldRegionName == newRegionName)
            return;

          if (entity.GetScene() && !context.history.IsLocked()) {
            context.history.ExecuteCommand(
                std::make_unique<PropertyChangeCommand<std::string>>(
                    *entity.GetScene(), entity.GetUUID(), oldRegionName, newRegionName,
                    [](GameObject &g, const std::string &val) {
                      if (auto *s = g.GetComponent<SpriteRenderer>()) {
                        s->RegionName = val;
                      }
                    },
                    newRegionName.empty() ? "Select Full Texture" : "Select Sprite Region"));
          } else {
            sprite->RegionName = newRegionName;
          }
        };

        ImGui::Spacing();
        if (ImGui::BeginCombo("Sprite Region", previewLabel.c_str())) {
          constexpr float kThumbBox = 18.0f;

          // Entry 0: Full Texture
          {
            const bool isSelected = sprite->RegionName.empty();
            if (sfmlTexture) {
              sf::Vector2u texSz = sfmlTexture->getSize();
              sf::Vector2f thumbSz = computeAspectThumbSize(
                  static_cast<int>(texSz.x), static_cast<int>(texSz.y), kThumbBox);
              ImGui::Image(*sfmlTexture, thumbSz);
              ImGui::SameLine(0.0f, 6.0f + (kThumbBox - thumbSz.x));
            }
            if (ImGui::Selectable("Full Texture", isSelected, 0, ImVec2(0.0f, kThumbBox))) {
              applyRegionSelection("");
            }
            if (isSelected) {
              ImGui::SetItemDefaultFocus();
            }
          }

          ImGui::Separator();

          // Named SpriteRegion entries with cropped UV thumbnails
          for (const auto &region : texMeta.Regions) {
            ImGui::PushID(region.Name.c_str());
            const bool isSelected = (sprite->RegionName == region.Name);

            if (sfmlTexture && region.Rect.size.x > 0 && region.Rect.size.y > 0) {
              sf::Sprite regionThumb(*sfmlTexture);
              regionThumb.setTextureRect(region.Rect);
              sf::Vector2f thumbSz = computeAspectThumbSize(
                  region.Rect.size.x, region.Rect.size.y, kThumbBox);
              ImGui::Image(regionThumb, thumbSz);
              ImGui::SameLine(0.0f, 6.0f + (kThumbBox - thumbSz.x));
            }

            if (ImGui::Selectable(region.Name.c_str(), isSelected, 0, ImVec2(0.0f, kThumbBox))) {
              applyRegionSelection(region.Name);
            }
            if (ImGui::IsItemHovered()) {
              ImGui::SetTooltip("Rect: (%d, %d, %d x %d)\nPivot: (%.2f, %.2f)\nBorder: (%d, %d, %d, %d)",
                                region.Rect.position.x, region.Rect.position.y,
                                region.Rect.size.x, region.Rect.size.y,
                                static_cast<double>(region.Pivot.x),
                                static_cast<double>(region.Pivot.y),
                                region.Border.x, region.Border.y,
                                region.Border.z, region.Border.w);
            }
            if (isSelected) {
              ImGui::SetItemDefaultFocus();
            }
            ImGui::PopID();
          }

          ImGui::EndCombo();
        }

        bool useRegionPivot = sprite->UseRegionPivot;
        if (ImGui::Checkbox("Use Region Pivot", &useRegionPivot)) {
          bool oldVal = sprite->UseRegionPivot;
          if (entity.GetScene() && !context.history.IsLocked()) {
            context.history.ExecuteCommand(
                std::make_unique<PropertyChangeCommand<bool>>(
                    *entity.GetScene(), entity.GetUUID(), oldVal, useRegionPivot,
                    [](GameObject &g, const bool &val) {
                      if (auto *s = g.GetComponent<SpriteRenderer>()) {
                        s->UseRegionPivot = val;
                      }
                    },
                    "Toggle Use Region Pivot"));
          } else {
            sprite->UseRegionPivot = useRegionPivot;
          }
        }
        if (useRegionPivot && !sprite->RegionName.empty()) {
          if (const auto *activeReg = texMeta.FindRegion(sprite->RegionName)) {
            ImGui::SameLine();
            ImGui::TextDisabled("(%.2f, %.2f)",
                                static_cast<double>(activeReg->Pivot.x),
                                static_cast<double>(activeReg->Pivot.y));
          }
        }
      }

      bool filterSmooth = texMeta.FilterSmooth;
      if (ImGui::Checkbox("Smooth Filtering", &filterSmooth)) {
        texMeta.FilterSmooth = filterSmooth;
        AssetManager::Get().SaveTextureMetadata(sprite->textureHandle);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Bilinear texture filtering (unchecked = pixel-art crisp). Saved to .elymeta.");
      }
    }
  }
}

void EntityInspectorPanel::DrawAudioSourceComponent(EditorContext &context,
                                                    GameObject &entity) {
  (void)context;
  auto *audio = entity.GetComponent<AudioSourceComponent>();
  if (!audio)
    return;

  if (ImGui::CollapsingHeader("Audio Source", ImGuiTreeNodeFlags_DefaultOpen)) {
    auto applyAudio = [&](const std::string &newPath) {
      std::string oldPath = audio->filepath;
      if (oldPath == newPath)
        return;

      if (entity.GetScene() && !context.history.IsLocked()) {
        context.history.ExecuteCommand(
            std::make_unique<PropertyChangeCommand<std::string>>(
                *entity.GetScene(), entity.GetUUID(), oldPath, newPath,
                [](GameObject &g, const std::string &path) {
                  auto *a = g.GetComponent<AudioSourceComponent>();
                  if (a) {
                    a->filepath = path;
                  }
                },
                !newPath.empty() ? "Assign Audio Clip" : "Clear Audio Clip"));
      } else {
        audio->filepath = newPath;
      }
      ELYSIUM_INFO("EntityInspector: Assigned audio file '{}' to entity '{}'",
                   newPath, entity.name);
    };

    // Audio slot with filename label, asset picker modal, and drag-and-drop
    ImGui::Spacing();
    ImGui::Text("Audio Clip Slot:");

    std::string audioLabel = "[ None (Audio Clip) ]";
    if (!audio->filepath.empty()) {
      audioLabel = std::filesystem::path(audio->filepath).filename().string();
    }

    float availW = ImGui::GetContentRegionAvail().x - 32.0f;
    if (availW < 60.0f) availW = 60.0f;

    bool openAudioPicker = false;
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.16f, 0.20f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.32f, 0.45f, 1.0f));
    if (ImGui::Button(audioLabel.c_str(), ImVec2(availW, 28.0f))) {
      openAudioPicker = true;
    }
    ImGui::PopStyleColor(2);

    if (ImGui::IsItemHovered()) {
      if (!audio->filepath.empty()) {
        ImGui::SetTooltip("File: %s\nClick to open Asset Picker or drag-and-drop from Content Browser",
                          audio->filepath.c_str());
      } else {
        ImGui::SetTooltip("Click to open Asset Picker or drag-and-drop from Content Browser");
      }
    }

    // Drag-and-drop target for audio files
    if (ImGui::BeginDragDropTarget()) {
      if (const ImGuiPayload *payload =
              ImGui::AcceptDragDropPayload(AssetPayloads::AUDIO)) {
        uint64_t droppedHandle = *reinterpret_cast<const uint64_t *>(payload->Data);
        const auto &meta = AssetManager::Get().GetMetadata(droppedHandle);
        if (static_cast<uint64_t>(meta.handle) != 0) {
          applyAudio(meta.filePath.generic_string());
        }
      } else if (const ImGuiPayload *genericPayload =
                     ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
        if (genericPayload->DataSize > static_cast<int>(sizeof(uint64_t))) {
          const wchar_t *path = reinterpret_cast<const wchar_t *>(genericPayload->Data);
          std::filesystem::path audioPath(path);
          applyAudio(audioPath.generic_string());
        }
      }
      ImGui::EndDragDropTarget();
    }

    ImGui::SameLine();
    if (ImGui::Button("X##ClearAudio", ImVec2(24.0f, 28.0f))) {
      applyAudio("");
    }
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("Clear assigned audio clip");
    }

    if (openAudioPicker) {
      UUID entityUUID = entity.GetUUID();
      Scene *scene = entity.GetScene();
      AssetHandle curHandle = 0;
      if (!audio->filepath.empty()) {
        curHandle = AssetManager::Get().GetHandleFromPath(audio->filepath);
      }
      AssetPickerModal::Open(
          "Select Audio Clip", AssetType::Audio, curHandle,
          [entityUUID, scene, &context](AssetHandle handle, const std::filesystem::path &path) {
            (void)handle;
            if (!scene)
              return;
            GameObject *target = scene->GetEntityByUUID(entityUUID);
            if (!target)
              return;
            auto *a = target->GetComponent<AudioSourceComponent>();
            if (!a)
              return;

            std::string oldPath = a->filepath;
            std::string newPath = path.generic_string();
            if (oldPath == newPath)
              return;

            if (!context.history.IsLocked()) {
              context.history.ExecuteCommand(
                  std::make_unique<PropertyChangeCommand<std::string>>(
                      *scene, entityUUID, oldPath, newPath,
                      [](GameObject &g, const std::string &p) {
                        auto *ac = g.GetComponent<AudioSourceComponent>();
                        if (ac) {
                          ac->filepath = p;
                        }
                      },
                      !newPath.empty() ? "Assign Audio Clip" : "Clear Audio Clip"));
            } else {
              a->filepath = newPath;
            }

            ELYSIUM_INFO("EntityInspector: Assigned audio file '{}' to entity '{}'",
                         newPath, target->name);
          });
    }

    // Manual Filepath buffer input
    char pathBuffer[512];
    std::strncpy(pathBuffer, audio->filepath.c_str(), sizeof(pathBuffer) - 1);
    pathBuffer[sizeof(pathBuffer) - 1] = '\0';
    if (ImGui::InputText("Sound Path", pathBuffer, sizeof(pathBuffer))) {
      applyAudio(pathBuffer);
    }

    // Playback preview controls
    ImGui::Spacing();
    if (ImGui::Button("Play")) {
      audio->Play();
    }
    ImGui::SameLine();
    if (ImGui::Button("Pause")) {
      audio->Pause();
    }
    ImGui::SameLine();
    if (ImGui::Button("Stop")) {
      audio->Stop();
    }

    ImGui::SameLine();
    if (audio->IsPlaying()) {
      ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.2f, 1.0f), "[Playing]");
    } else if (audio->IsPaused()) {
      ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "[Paused]");
    } else {
      ImGui::TextDisabled("[Stopped]");
    }

    ImGui::Spacing();
    ImGui::SliderFloat("Volume", &audio->volume, 0.0f, 100.0f, "%.1f");
    if (ImGui::IsItemActivated()) {
      m_dragStartFloat = audio->volume;
    }
    if (ImGui::IsItemDeactivatedAfterEdit() && m_dragStartFloat != audio->volume) {
      if (entity.GetScene()) {
        float oldVol = m_dragStartFloat;
        float newVol = audio->volume;
        context.history.PushExecutedCommand(std::make_unique<PropertyChangeCommand<float>>(
            *entity.GetScene(), entity.GetUUID(), oldVol, newVol,
            [](GameObject &g, const float &val) {
              auto *a = g.GetComponent<AudioSourceComponent>();
              if (a) a->volume = val;
            },
            "Change Audio Volume"));
      }
    }

    ImGui::SliderFloat("Pitch", &audio->pitch, 0.1f, 3.0f, "%.2f");
    if (ImGui::IsItemActivated()) {
      m_dragStartFloat = audio->pitch;
    }
    if (ImGui::IsItemDeactivatedAfterEdit() && m_dragStartFloat != audio->pitch) {
      if (entity.GetScene()) {
        float oldPitch = m_dragStartFloat;
        float newPitch = audio->pitch;
        context.history.PushExecutedCommand(std::make_unique<PropertyChangeCommand<float>>(
            *entity.GetScene(), entity.GetUUID(), oldPitch, newPitch,
            [](GameObject &g, const float &val) {
              auto *a = g.GetComponent<AudioSourceComponent>();
              if (a) a->pitch = val;
            },
            "Change Audio Pitch"));
      }
    }

    bool playOnAwake = audio->playOnAwake;
    if (ImGui::Checkbox("Play On Awake", &playOnAwake)) {
      audio->playOnAwake = playOnAwake;
      if (entity.GetScene()) {
        context.history.PushExecutedCommand(std::make_unique<PropertyChangeCommand<bool>>(
            *entity.GetScene(), entity.GetUUID(), !playOnAwake, playOnAwake,
            [](GameObject &g, const bool &val) {
              auto *a = g.GetComponent<AudioSourceComponent>();
              if (a) a->playOnAwake = val;
            },
            "Toggle Play On Awake"));
      }
    }

    ImGui::SameLine();
    bool loop = audio->loop;
    if (ImGui::Checkbox("Loop", &loop)) {
      audio->loop = loop;
      if (entity.GetScene()) {
        context.history.PushExecutedCommand(std::make_unique<PropertyChangeCommand<bool>>(
            *entity.GetScene(), entity.GetUUID(), !loop, loop,
            [](GameObject &g, const bool &val) {
              auto *a = g.GetComponent<AudioSourceComponent>();
              if (a) a->loop = val;
            },
            "Toggle Audio Loop"));
      }
    }

    ImGui::Separator();
    ImGui::Checkbox("Spatial Audio (3D)", &audio->isSpatial);

    if (audio->isSpatial) {
      ImGui::DragFloat("Min Distance", &audio->minDistance, 0.1f, 0.1f, 100.0f);
      ImGui::DragFloat("Attenuation", &audio->attenuation, 0.05f, 0.0f, 10.0f);
      ImGui::TextDisabled("Source Pos: (%.2f, %.2f, %.2f)",
                          static_cast<double>(entity.position.x),
                          static_cast<double>(entity.position.y),
                          static_cast<double>(entity.position.z));
    }
  }
}

void EntityInspectorPanel::DrawCameraComponent(EditorContext &context,
                                               Scene &scene,
                                               GameObject &entity) {
  (void)context;
  (void)scene;
  auto *cam = entity.GetComponent<CameraComponent>();
  if (!cam)
    return;

  bool open = ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen);
  if (ImGui::BeginPopupContextItem("CameraComponentContext")) {
    if (ImGui::MenuItem("Remove Component")) {
      auto it = std::find_if(entity.components.begin(), entity.components.end(),
                             [](const std::unique_ptr<Component> &c) {
                               return dynamic_cast<CameraComponent *>(c.get()) != nullptr;
                             });
      if (it != entity.components.end()) {
        entity.components.erase(it);
        ELYSIUM_INFO("Removed CameraComponent from entity: {}", entity.name);
      }
      ImGui::EndPopup();
      return;
    }
    ImGui::EndPopup();
  }

  if (open) {
    // Orthographic Size
    float size = cam->Camera.GetOrthographicSize();
    if (ImGui::DragFloat("Size", &size, 0.1f, 0.1f, 1000.0f, "%.2f")) {
      cam->Camera.SetOrthographicSize(size);
    }
    if (ImGui::IsItemActivated()) {
      m_dragStartFloat = cam->Camera.GetOrthographicSize();
    }
    if (ImGui::IsItemDeactivatedAfterEdit() && m_dragStartFloat != cam->Camera.GetOrthographicSize()) {
      float oldSize = m_dragStartFloat;
      float newSize = cam->Camera.GetOrthographicSize();
      context.history.PushExecutedCommand(std::make_unique<PropertyChangeCommand<float>>(
          scene, entity.GetUUID(), oldSize, newSize,
          [](GameObject &g, const float &val) {
            auto *c = g.GetComponent<CameraComponent>();
            if (c) c->Camera.SetOrthographicSize(val);
          },
          "Change Camera Size"));
    }

    // Near and Far clipping planes
    float nearClip = cam->Camera.GetNearClip();
    if (ImGui::DragFloat("Near Clip", &nearClip, 0.1f, -1000.0f, 1000.0f, "%.2f")) {
      cam->Camera.SetNearClip(nearClip);
    }

    float farClip = cam->Camera.GetFarClip();
    if (ImGui::DragFloat("Far Clip", &farClip, 0.1f, -1000.0f, 1000.0f, "%.2f")) {
      cam->Camera.SetFarClip(farClip);
    }

    // Primary Camera toggle
    bool primary = cam->Primary;
    if (ImGui::Checkbox("Primary", &primary)) {
      cam->Primary = primary;
      context.history.PushExecutedCommand(std::make_unique<PropertyChangeCommand<bool>>(
          scene, entity.GetUUID(), !primary, primary,
          [](GameObject &g, const bool &val) {
            auto *c = g.GetComponent<CameraComponent>();
            if (c) c->Primary = val;
          },
          primary ? "Set Primary Camera" : "Unset Primary Camera"));
    }

    // Fixed Aspect Ratio toggle
    bool fixedAspect = cam->FixedAspectRatio;
    if (ImGui::Checkbox("Fixed Aspect Ratio", &fixedAspect)) {
      cam->FixedAspectRatio = fixedAspect;
      context.history.PushExecutedCommand(std::make_unique<PropertyChangeCommand<bool>>(
          scene, entity.GetUUID(), !fixedAspect, fixedAspect,
          [](GameObject &g, const bool &val) {
            auto *c = g.GetComponent<CameraComponent>();
            if (c) c->FixedAspectRatio = val;
          },
          "Toggle Fixed Aspect Ratio"));
    }

    if (cam->FixedAspectRatio) {
      float aspect = cam->Camera.GetAspectRatio();
      if (ImGui::DragFloat("Aspect Ratio", &aspect, 0.01f, 0.1f, 10.0f, "%.3f")) {
        cam->Camera.SetAspectRatio(aspect);
      }
    }

    // Clear Color
    float clearColor[4] = {
      static_cast<float>(cam->ClearColor.r) / 255.0f,
      static_cast<float>(cam->ClearColor.g) / 255.0f,
      static_cast<float>(cam->ClearColor.b) / 255.0f,
      static_cast<float>(cam->ClearColor.a) / 255.0f
    };
    if (ImGui::ColorEdit4("Clear Color", clearColor)) {
      cam->ClearColor = sf::Color(
        static_cast<uint8_t>(std::clamp(clearColor[0] * 255.0f, 0.0f, 255.0f)),
        static_cast<uint8_t>(std::clamp(clearColor[1] * 255.0f, 0.0f, 255.0f)),
        static_cast<uint8_t>(std::clamp(clearColor[2] * 255.0f, 0.0f, 255.0f)),
        static_cast<uint8_t>(std::clamp(clearColor[3] * 255.0f, 0.0f, 255.0f))
      );
    }
  }
}

void EntityInspectorPanel::DrawCustomComponents(EditorContext &context,
                                                GameObject &entity) {
  (void)context;
  if (entity.components.empty())
    return;

  if (ImGui::CollapsingHeader("Attached Components",
                              ImGuiTreeNodeFlags_DefaultOpen)) {
    for (size_t i = 0; i < entity.components.size(); ++i) {
      ImGui::PushID(static_cast<int>(i));
      ImGui::BulletText("Custom Component #%zu", i + 1);
      ImGui::PopID();
    }
  }
}

} // namespace Elysium
