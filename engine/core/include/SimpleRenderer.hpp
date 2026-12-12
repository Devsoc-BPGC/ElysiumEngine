#ifndef SIMPLERENDERER_HPP
#define SIMPLERENDERER_HPP

#include "BroadPhase.hpp"
#include "CameraComponent.hpp"
#include "Scene.hpp"
#include "SpriteRenderer.hpp"
#include <SFML/Graphics.hpp>
#include <optional>

class SimpleRenderer {
public:
  float pixelsPerMeter;
  bool drawDebugGrid = false;
  bool drawPhysicsColliders = true;
  bool drawAABBs = false;
  bool drawCameraFrustum = true;
  bool drawBoundaryBox = false;
  bool drawSelectionHighlight = true;
  sf::Color clearColor = sf::Color(56, 56, 56, 255);
  uint32_t drawCalls = 0;
  uint32_t primitivesCount = 0;
  std::shared_ptr<GameObject> selectedEntity = nullptr;

  /**
   * @brief Performs a 2D point-in-bounds hit-test across all active entities in the scene.
   * Evaluates SpriteRenderer geometries, physics colliders, and fallback transform bounds.
   * Selects the top-most overlapping entity (highest Z-index / layer order).
   * @param scene The active scene containing entities.
   * @param worldPoint Coordinates in 2D world space (meters).
   * @return Pointer to top-most hit GameObject or nullptr if clicked on empty space.
   */
  std::shared_ptr<GameObject> PickEntity(Scene &scene, const Vec2 &worldPoint) const;

  explicit SimpleRenderer(float ppm = 50.0f)
      : pixelsPerMeter(ppm), m_window(nullptr) {}

  SimpleRenderer(sf::RenderWindow &window, float ppm = 50.0f)
      : pixelsPerMeter(ppm), m_window(&window) {}

  void Render(Scene &scene);
  void Render(sf::RenderTarget &target, Scene &scene,
              const std::optional<sf::View> &view = std::nullopt);

  void DrawCameraFrustum(sf::RenderTarget &target, const GameObject &cameraEntity,
                         const Elysium::CameraComponent &cameraComp, float ptm);

private:
  void DrawSelectionHighlight(sf::RenderTarget &target, const GameObject &obj, float ptm);

  sf::RenderWindow *m_window = nullptr;
};

#endif
