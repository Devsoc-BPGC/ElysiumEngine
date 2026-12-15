/**
 * @file SimpleRenderer.cpp
 * @brief Implementation of 2D scene rendering, sub-sprite region resolution, and mouse picking.
 */

#include "elypch.hpp"
#include "SimpleRenderer.hpp"
#include "AssetManager.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace {

struct ResolvedSpriteVisual {
  std::shared_ptr<sf::Texture> managedTexture;
  const sf::Texture *texture = nullptr;
  sf::IntRect textureRect{{0, 0}, {0, 0}};
  bool hasCustomRect = false;
  Vec2 effectivePivot{0.5f, 0.5f};
};

Vec2 ResolveEffectivePivot(const SpriteRenderer &sprite) {
  Vec2 pivot = sprite.Pivot;
  if (!sprite.RegionName.empty() && sprite.textureHandle != 0 && sprite.UseRegionPivot) {
    const auto &texMeta = Elysium::AssetManager::Get().GetTextureMetadata(sprite.textureHandle);
    if (const auto *region = texMeta.FindRegion(sprite.RegionName)) {
      pivot = Vec2(region->Pivot.x, region->Pivot.y);
    }
  }
  return pivot;
}

ResolvedSpriteVisual ResolveSpriteVisual(const SpriteRenderer &sprite) {
  ResolvedSpriteVisual result;
  result.effectivePivot = sprite.Pivot;

  if (sprite.isTextured) {
    if (sprite.textureHandle != 0 &&
        Elysium::AssetManager::Get().HasAsset(sprite.textureHandle)) {
      result.managedTexture =
          Elysium::AssetManager::Get().Load<sf::Texture>(sprite.textureHandle);
      result.texture = result.managedTexture.get();
    }
    if (!result.texture && sprite.texture) {
      result.texture = &sprite.texture->GetTexture();
    }
  }

  if (!sprite.RegionName.empty() && sprite.textureHandle != 0) {
    const auto &texMeta = Elysium::AssetManager::Get().GetTextureMetadata(sprite.textureHandle);
    if (const auto *region = texMeta.FindRegion(sprite.RegionName)) {
      if (region->Rect.size.x != 0 && region->Rect.size.y != 0) {
        result.textureRect = region->Rect;
        result.hasCustomRect = true;
      }
      if (sprite.UseRegionPivot) {
        result.effectivePivot = Vec2(region->Pivot.x, region->Pivot.y);
      }
    }
  } else if (sprite.RegionName.empty() &&
             sprite.CustomRect.size.x != 0 && sprite.CustomRect.size.y != 0) {
    result.textureRect = sprite.CustomRect;
    result.hasCustomRect = true;
  }

  if (result.texture && !result.hasCustomRect) {
    sf::Vector2u texSize = result.texture->getSize();
    result.textureRect = sf::IntRect(
        {0, 0}, {static_cast<int>(texSize.x), static_cast<int>(texSize.y)});
  }

  return result;
}

bool IsPointInEntity(const GameObject &obj, const Vec2 &point) {
  // 1. Test SpriteRenderer if attached
  auto *sprite = const_cast<GameObject &>(obj).GetComponent<SpriteRenderer>();
  if (sprite) {
    Vec3 objWorldPos = obj.GetWorldPosition();
    Quat q = obj.GetWorldRotation();
    Vec3 objWorldScale = obj.GetWorldScale();

    float objAngleDeg = 2.0f * std::atan2(q.z, q.w) * 180.0f / PI;
    float totalAngleDeg = objAngleDeg + sprite->LocalRotationOffset;
    float totalAngleRad = totalAngleDeg * PI / 180.0f;

    Vec3 scaledOffset(sprite->LocalPositionOffset.x * objWorldScale.x,
                      sprite->LocalPositionOffset.y * objWorldScale.y, 0.0f);
    Vec3 worldPos = objWorldPos + q.RotateVector(scaledOffset);

    Vec2 compoundScale(objWorldScale.x * sprite->LocalScaleOffset.x,
                       objWorldScale.y * sprite->LocalScaleOffset.y);
    Vec2 effectivePivot = ResolveEffectivePivot(*sprite);

    // Transform world point into sprite's local rotated space
    float dx = point.x - worldPos.x;
    float dy = point.y - worldPos.y;
    float cosA = std::cos(-totalAngleRad);
    float sinA = std::sin(-totalAngleRad);
    float localX = dx * cosA - dy * sinA;
    float localY = dx * sinA + dy * cosA;

    if (sprite->isCircle) {
      float r = sprite->radius * std::abs(compoundScale.x);
      if (r <= 0.0f) r = 0.5f;
      float cx = (0.5f - effectivePivot.x) * 2.0f * r;
      float cy = (0.5f - effectivePivot.y) * 2.0f * r;
      float distSq = (localX - cx) * (localX - cx) + (localY - cy) * (localY - cy);
      if (distSq <= r * r) {
        return true;
      }
    } else {
      float w = sprite->size.x * std::abs(compoundScale.x);
      float h = sprite->size.y * std::abs(compoundScale.y);
      if (w <= 0.0f) w = 1.0f;
      if (h <= 0.0f) h = 1.0f;

      float minX = -w * effectivePivot.x;
      float maxX = minX + w;
      float minY = -h * effectivePivot.y;
      float maxY = minY + h;

      if (localX >= minX && localX <= maxX && localY >= minY && localY <= maxY) {
        return true;
      }
    }
  }

  // 2. Test Physics Colliders if RigidBody is attached
  if (obj.rigidBody && !obj.rigidBody->colliders.empty()) {
    const auto &body = obj.rigidBody;
    for (const auto &col : body->colliders) {
      Vec3 globalPos = body->LocalToGlobal(col.localCentroid);

      if (col.type == ColliderType::Sphere) {
        float distSq = (point.x - globalPos.x) * (point.x - globalPos.x) +
                       (point.y - globalPos.y) * (point.y - globalPos.y);
        if (distSq <= col.radius * col.radius) {
          return true;
        }
      } else if (col.type == ColliderType::Box) {
        Quat q = body->orientation.ToQuat();
        float angleRad = 2.0f * std::atan2(q.z, q.w);

        float dx = point.x - globalPos.x;
        float dy = point.y - globalPos.y;
        float cosA = std::cos(-angleRad);
        float sinA = std::sin(-angleRad);
        float lx = std::abs(dx * cosA - dy * sinA);
        float ly = std::abs(dx * sinA + dy * cosA);

        if (lx <= col.halfExtents.x && ly <= col.halfExtents.y) {
          return true;
        }
      } else if (col.type == ColliderType::Polygon) {
        auto verts = col.GetWorldVertices(*body);
        if (verts.size() >= 3) {
          bool inside = false;
          size_t j = verts.size() - 1;
          for (size_t i = 0; i < verts.size(); ++i) {
            if ((verts[i].y > point.y) != (verts[j].y > point.y) &&
                (point.x < (verts[j].x - verts[i].x) * (point.y - verts[i].y) /
                               (verts[j].y - verts[i].y) +
                           verts[i].x)) {
              inside = !inside;
            }
            j = i;
          }
          if (inside) {
            return true;
          }
        }
      }
    }
  }

  // 3. Test CameraComponent bounds (1.0m x 1.0m around center)
  auto *cam = const_cast<GameObject &>(obj).GetComponent<Elysium::CameraComponent>();
  if (cam) {
    Vec3 worldPos = obj.GetWorldPosition();
    float halfSize = 0.5f;
    if (std::abs(point.x - worldPos.x) <= halfSize &&
        std::abs(point.y - worldPos.y) <= halfSize) {
      return true;
    }
  }

  // 4. Fallback hit bounds for empty / transform-only entities (0.6m x 0.6m)
  if (!sprite && (!obj.rigidBody || obj.rigidBody->colliders.empty())) {
    Vec3 worldPos = obj.GetWorldPosition();
    float halfSize = 0.3f;
    if (std::abs(point.x - worldPos.x) <= halfSize &&
        std::abs(point.y - worldPos.y) <= halfSize) {
      return true;
    }
  }

  return false;
}

} // anonymous namespace

void SimpleRenderer::Render(Scene &scene) {
  if (m_window) {
    Render(*m_window, scene);
    m_window->display();
  }
}

void SimpleRenderer::Render(sf::RenderTarget &target, Scene &scene,
                            const std::optional<sf::View> &view) {
  drawCalls = 0;
  primitivesCount = 0;

  if (view.has_value()) {
    target.setView(*view);
  } else {
    target.setView(target.getDefaultView());
  }

  target.clear(clearColor);

  float ptm = pixelsPerMeter;

  // Draw Debug Grid
  if (drawDebugGrid) {
    float cellSize = BroadPhase::CELL_SIZE * ptm;
    sf::Vector2u targetSize = target.getSize();

    sf::VertexArray lines(sf::PrimitiveType::Lines);
    sf::Color gridColor(60, 60, 60, 150);

    // Vertical lines
    for (float x = 0; x <= static_cast<float>(targetSize.x); x += cellSize) {
      lines.append(sf::Vertex({x, 0}, gridColor));
      lines.append(
          sf::Vertex({x, static_cast<float>(targetSize.y)}, gridColor));
    }
    // Horizontal lines
    for (float y = 0; y <= static_cast<float>(targetSize.y); y += cellSize) {
      lines.append(sf::Vertex({0, y}, gridColor));
      lines.append(
          sf::Vertex({static_cast<float>(targetSize.x), y}, gridColor));
    }
    target.draw(lines);
    drawCalls++;
  }

  // Draw the Boundary Box
  if (drawBoundaryBox) {
    sf::RectangleShape boundaryVisual;
    boundaryVisual.setSize(
        {scene.physicsWorld.boundaryHalfExtents.x * 2.0f * ptm,
         scene.physicsWorld.boundaryHalfExtents.y * 2.0f * ptm});
    boundaryVisual.setOrigin({scene.physicsWorld.boundaryHalfExtents.x * ptm,
                              scene.physicsWorld.boundaryHalfExtents.y * ptm});
    boundaryVisual.setPosition({scene.physicsWorld.boundaryCenter.x * ptm,
                                scene.physicsWorld.boundaryCenter.y * ptm});
    boundaryVisual.setFillColor(sf::Color::Transparent);
    boundaryVisual.setOutlineThickness(5.0f);
    boundaryVisual.setOutlineColor(sf::Color::White);
    boundaryVisual.setRotation(
        sf::radians(scene.physicsWorld.boundaryRotation));
    target.draw(boundaryVisual);
    drawCalls++;
    primitivesCount++;
  }

  for (auto &obj : scene.objects) {
    if (!obj || !obj->active)
      continue;

    // Render SpriteRenderer component if attached
    auto *sprite = obj->GetComponent<SpriteRenderer>();
    if (sprite) {
      // Calculate compound transform using world transform
      Vec3 objWorldPos = obj->GetWorldPosition();
      Quat q = obj->GetWorldRotation();
      Vec3 objWorldScale = obj->GetWorldScale();

      float objAngleDeg = 2.0f * std::atan2(q.z, q.w) * 180.0f / PI;
      float totalAngleDeg = objAngleDeg + sprite->LocalRotationOffset;

      // Position: world position + rotated & scaled local offset
      Vec3 scaledOffset(sprite->LocalPositionOffset.x * objWorldScale.x,
                        sprite->LocalPositionOffset.y * objWorldScale.y, 0.0f);
      Vec3 worldPos = objWorldPos + q.RotateVector(scaledOffset);
      sf::Vector2f screenPos(worldPos.x * ptm, worldPos.y * ptm);

      // Compound scale
      sf::Vector2f compoundScale(objWorldScale.x * sprite->LocalScaleOffset.x,
                                 objWorldScale.y * sprite->LocalScaleOffset.y);

      ResolvedSpriteVisual visual = ResolveSpriteVisual(*sprite);

      if (sprite->isTextured && visual.texture) {
        sf::Sprite spriteRenderer(*visual.texture);
        spriteRenderer.setTextureRect(visual.textureRect);

        float rectW = static_cast<float>(std::abs(visual.textureRect.size.x));
        float rectH = static_cast<float>(std::abs(visual.textureRect.size.y));

        spriteRenderer.setOrigin({rectW * visual.effectivePivot.x,
                                  rectH * visual.effectivePivot.y});
        // Texture scale must account for sprite->size relative to active sub-region dimensions
        float sx = (sprite->size.x * ptm) / (rectW > 0.0f ? rectW : 1.0f);
        float sy = (sprite->size.y * ptm) / (rectH > 0.0f ? rectH : 1.0f);
        spriteRenderer.setScale({compoundScale.x * sx, compoundScale.y * sy});
        spriteRenderer.setPosition(screenPos);
        spriteRenderer.setColor(sprite->color);
        spriteRenderer.setRotation(sf::degrees(totalAngleDeg));
        target.draw(spriteRenderer);
        drawCalls++;
        primitivesCount++;
      } else {
        if (sprite->isCircle) {
          float screenRadius = sprite->radius * ptm;
          sf::CircleShape shape(screenRadius);
          shape.setFillColor(sprite->color);
          // Pivot on circle: bounding box width and height is 2 * screenRadius
          shape.setOrigin({2.0f * screenRadius * visual.effectivePivot.x,
                           2.0f * screenRadius * visual.effectivePivot.y});
          shape.setScale(compoundScale);
          shape.setPosition(screenPos);
          shape.setRotation(sf::degrees(totalAngleDeg));
          target.draw(shape);
          drawCalls++;
          primitivesCount++;
        } else {
          sf::RectangleShape shape;
          float w = sprite->size.x * ptm;
          float h = sprite->size.y * ptm;
          shape.setSize({w, h});
          shape.setOrigin({w * visual.effectivePivot.x, h * visual.effectivePivot.y});
          shape.setScale(compoundScale);
          shape.setPosition(screenPos);
          shape.setFillColor(sprite->color);
          shape.setRotation(sf::degrees(totalAngleDeg));
          target.draw(shape);
          drawCalls++;
          primitivesCount++;
        }
      }
    }

    if (!obj->rigidBody || !drawPhysicsColliders)
      continue;

    auto &body = obj->rigidBody;

    // Draw Colliders
    for (auto &col : body->colliders) {
      Vec3 globalPos = body->LocalToGlobal(col.localCentroid);

      if (col.type == ColliderType::Sphere) {
        float screenRadius = col.radius * ptm;
        sf::CircleShape shape(screenRadius);
        if (sprite) {
          shape.setFillColor(sf::Color::Transparent);
          shape.setOutlineColor(sf::Color::White);
          shape.setOutlineThickness(1.5f);
        } else {
          shape.setFillColor(sf::Color::White);
        }
        shape.setOrigin({screenRadius, screenRadius});
        shape.setPosition({globalPos.x * ptm, globalPos.y * ptm});
        target.draw(shape);
        drawCalls++;
        primitivesCount++;
      } else if (col.type == ColliderType::Box) {
        sf::RectangleShape shape;
        shape.setSize(
            {col.halfExtents.x * 2.0f * ptm, col.halfExtents.y * 2.0f * ptm});
        shape.setOrigin({col.halfExtents.x * ptm, col.halfExtents.y * ptm});
        shape.setPosition({globalPos.x * ptm, globalPos.y * ptm});
        if (sprite) {
          shape.setFillColor(sf::Color::Transparent);
          shape.setOutlineColor(sf::Color(200, 200, 200));
          shape.setOutlineThickness(1.5f);
        } else {
          shape.setFillColor(sf::Color(100, 100, 100)); // Grey for boxes
        }

        // Simple rotation for the box
        Quat q = body->orientation.ToQuat();
        // We only care about Z rotation for 2D SFML
        float angle = 2.0f * std::atan2(q.z, q.w) * 180.0f / PI;
        shape.setRotation(sf::degrees(angle));

        target.draw(shape);
        drawCalls++;
        primitivesCount++;
      }

      if (drawDebugGrid) {
        // Draw Centroid
        sf::CircleShape centroidDot(2.0f);
        centroidDot.setFillColor(sf::Color::Red);
        centroidDot.setOrigin({2.0f, 2.0f});
        centroidDot.setPosition(
            {body->globalCentroid.x * ptm, body->globalCentroid.y * ptm});
        target.draw(centroidDot);
        drawCalls++;
      }

      if (drawAABBs) {
        // Draw AABB (Optional/Debug)
        AABB bounds = body->GetAABB();
        sf::RectangleShape aabbVisual;
        aabbVisual.setPosition({bounds.min.x * ptm, bounds.min.y * ptm});
        aabbVisual.setSize({(bounds.max.x - bounds.min.x) * ptm,
                            (bounds.max.y - bounds.min.y) * ptm});
        aabbVisual.setFillColor(sf::Color::Transparent);
        aabbVisual.setOutlineColor(sf::Color(0, 255, 0, 100));
        aabbVisual.setOutlineThickness(1.0f);
        target.draw(aabbVisual);
        drawCalls++;
      }
    }
  }

  // Draw Camera Frustum Gizmos in Edit mode / debug mode
  if (drawCameraFrustum) {
    for (const auto &obj : scene.objects) {
      if (!obj || !obj->active)
        continue;
      const auto *cam = const_cast<GameObject *>(obj.get())->GetComponent<Elysium::CameraComponent>();
      if (cam) {
        DrawCameraFrustum(target, *obj, *cam, ptm);
      }
    }
  }

  // Draw selection highlight for the active selected entity
  if (drawSelectionHighlight && selectedEntity && selectedEntity->active) {
    DrawSelectionHighlight(target, *selectedEntity, ptm);
  }
}

void SimpleRenderer::DrawCameraFrustum(sf::RenderTarget &target, const GameObject &cameraEntity,
                                       const Elysium::CameraComponent &cameraComp, float ptm) {
  Vec3 camPos = cameraEntity.GetWorldPosition();
  Quat q = cameraEntity.GetWorldRotation();
  float angleDeg = 2.0f * std::atan2(q.z, q.w) * 180.0f / PI;

  float h = cameraComp.Camera.GetOrthographicSize() * ptm;
  float w = cameraComp.Camera.GetOrthographicSize() * cameraComp.Camera.GetAspectRatio() * ptm;

  sf::RectangleShape frustumVisual({w, h});
  frustumVisual.setOrigin({w * 0.5f, h * 0.5f});
  frustumVisual.setPosition({camPos.x * ptm, camPos.y * ptm});
  frustumVisual.setRotation(sf::degrees(angleDeg));
  frustumVisual.setFillColor(sf::Color::Transparent);

  bool isSelected = (selectedEntity.get() == &cameraEntity);
  if (isSelected) {
    frustumVisual.setOutlineColor(sf::Color(50, 200, 255, 230)); // Bright cyan
    frustumVisual.setOutlineThickness(2.5f);
  } else if (cameraComp.Primary) {
    frustumVisual.setOutlineColor(sf::Color(50, 180, 240, 160)); // Cyan for primary
    frustumVisual.setOutlineThickness(1.5f);
  } else {
    frustumVisual.setOutlineColor(sf::Color(150, 150, 150, 120)); // Dim grey for non-primary
    frustumVisual.setOutlineThickness(1.0f);
  }
  target.draw(frustumVisual);

  // Top lens/direction notch on frustum
  float notchW = std::min(w * 0.25f, 24.0f);
  sf::RectangleShape notch({notchW, 6.0f});
  notch.setOrigin({notchW * 0.5f, h * 0.5f + 6.0f});
  notch.setPosition({camPos.x * ptm, camPos.y * ptm});
  notch.setRotation(sf::degrees(angleDeg));
  notch.setFillColor(isSelected ? sf::Color(50, 200, 255, 230)
                                : sf::Color(50, 180, 240, 160));
  target.draw(notch);

  drawCalls += 2;
  primitivesCount += 2;
}

void SimpleRenderer::DrawSelectionHighlight(sf::RenderTarget &target, const GameObject &obj, float ptm) {
  auto *sprite = const_cast<GameObject &>(obj).GetComponent<SpriteRenderer>();
  Vec3 objWorldPos = obj.GetWorldPosition();
  Quat q = obj.GetWorldRotation();
  Vec3 objWorldScale = obj.GetWorldScale();
  float objAngleDeg = 2.0f * std::atan2(q.z, q.w) * 180.0f / PI;

  sf::Color selectOutlineColor(255, 215, 0, 240); // Golden yellow

  if (sprite) {
    float totalAngleDeg = objAngleDeg + sprite->LocalRotationOffset;
    Vec3 scaledOffset(sprite->LocalPositionOffset.x * objWorldScale.x,
                      sprite->LocalPositionOffset.y * objWorldScale.y, 0.0f);
    Vec3 worldPos = objWorldPos + q.RotateVector(scaledOffset);
    sf::Vector2f screenPos(worldPos.x * ptm, worldPos.y * ptm);
    sf::Vector2f compoundScale(objWorldScale.x * sprite->LocalScaleOffset.x,
                               objWorldScale.y * sprite->LocalScaleOffset.y);
    Vec2 effectivePivot = ResolveEffectivePivot(*sprite);

    if (sprite->isCircle) {
      float r = sprite->radius * std::abs(compoundScale.x) * ptm + 3.0f;
      sf::CircleShape highlight(r);
      highlight.setFillColor(sf::Color::Transparent);
      highlight.setOutlineColor(selectOutlineColor);
      highlight.setOutlineThickness(2.0f);
      highlight.setOrigin({r, r});
      highlight.setPosition(screenPos);
      target.draw(highlight);
    } else {
      float w = sprite->size.x * std::abs(compoundScale.x) * ptm + 6.0f;
      float h = sprite->size.y * std::abs(compoundScale.y) * ptm + 6.0f;
      sf::RectangleShape highlight({w, h});
      highlight.setOrigin({w * effectivePivot.x, h * effectivePivot.y});
      highlight.setPosition(screenPos);
      highlight.setFillColor(sf::Color::Transparent);
      highlight.setOutlineColor(selectOutlineColor);
      highlight.setOutlineThickness(2.0f);
      highlight.setRotation(sf::degrees(totalAngleDeg));
      target.draw(highlight);
    }
    drawCalls++;
  } else if (obj.rigidBody && !obj.rigidBody->colliders.empty()) {
    auto &body = obj.rigidBody;
    for (const auto &col : body->colliders) {
      Vec3 globalPos = body->LocalToGlobal(col.localCentroid);
      if (col.type == ColliderType::Sphere) {
        float r = col.radius * ptm + 3.0f;
        sf::CircleShape highlight(r);
        highlight.setFillColor(sf::Color::Transparent);
        highlight.setOutlineColor(selectOutlineColor);
        highlight.setOutlineThickness(2.0f);
        highlight.setOrigin({r, r});
        highlight.setPosition({globalPos.x * ptm, globalPos.y * ptm});
        target.draw(highlight);
      } else if (col.type == ColliderType::Box) {
        float w = col.halfExtents.x * 2.0f * ptm + 6.0f;
        float h = col.halfExtents.y * 2.0f * ptm + 6.0f;
        sf::RectangleShape highlight({w, h});
        highlight.setOrigin({w * 0.5f, h * 0.5f});
        highlight.setPosition({globalPos.x * ptm, globalPos.y * ptm});
        highlight.setFillColor(sf::Color::Transparent);
        highlight.setOutlineColor(selectOutlineColor);
        highlight.setOutlineThickness(2.0f);
        Quat bq = body->orientation.ToQuat();
        float angle = 2.0f * std::atan2(bq.z, bq.w) * 180.0f / PI;
        highlight.setRotation(sf::degrees(angle));
        target.draw(highlight);
      }
      drawCalls++;
    }
  } else {
    // Fallback for transform-only entities
    float size = 0.6f * ptm;
    sf::RectangleShape highlight({size, size});
    highlight.setOrigin({size * 0.5f, size * 0.5f});
    highlight.setPosition({objWorldPos.x * ptm, objWorldPos.y * ptm});
    highlight.setFillColor(sf::Color::Transparent);
    highlight.setOutlineColor(selectOutlineColor);
    highlight.setOutlineThickness(2.0f);
    highlight.setRotation(sf::degrees(objAngleDeg));
    target.draw(highlight);
    drawCalls++;
  }
}

std::shared_ptr<GameObject> SimpleRenderer::PickEntity(Scene &scene,
                                                       const Vec2 &worldPoint) const {
  std::shared_ptr<GameObject> bestHit = nullptr;
  float bestZ = -std::numeric_limits<float>::infinity();
  size_t bestIndex = 0;

  for (size_t i = 0; i < scene.objects.size(); ++i) {
    const auto &obj = scene.objects[i];
    if (!obj || !obj->active) {
      continue;
    }

    if (IsPointInEntity(*obj, worldPoint)) {
      float z = obj->GetWorldPosition().z;
      // Prioritize higher Z-depth; if equal, prioritize later draw order (rendered on top)
      if (!bestHit || z > bestZ || (z == bestZ && i >= bestIndex)) {
        bestHit = obj;
        bestZ = z;
        bestIndex = i;
      }
    }
  }

  return bestHit;
}
