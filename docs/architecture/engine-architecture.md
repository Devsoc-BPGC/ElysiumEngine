# Engine Architecture & Contributor Guide

This document describes Elysium Engine's core runtime subsystems, editor state patterns, 2D physics pipeline, and repository conventions for contributors.

---

## High-Level Module Map

```text
ElysiumEngine/
├── app/                         # Client entry point (ElysiumApp / Sandbox)
├── cmake/platform/              # LIBDIR, find_package, and FetchContent SDK resolution
├── extern/                      # Vendored Dear ImGui (v1.91.5) and ImGui-SFML
└── engine/
    ├── core/                    # Application, Window, LayerStack, Scene, GameObject, Renderer, Audio, Project
    ├── events/                  # Typed Event hierarchy & EventDispatcher
    ├── editor/                  # EditorLayer, Panels, AssetManager, CommandHistory, TransformGizmo, ProjectHub
    ├── physics/                 # RigidBody, Collider, PhysicsWorld, BroadPhase, NarrowPhase, SAT, CoreMath
    └── scripting/               # C++ Entity wrapper, Script lifecycle base, ScriptingWorld, ScriptingInput
```

---

## 1. Entity Identification (`UUID` & `EntityHandle`)

### 64-Bit `UUID` ([`engine/core/include/UUID.hpp`](../../engine/core/include/UUID.hpp))
- Every `GameObject` and registered asset (`AssetHandle = UUID`) is identified by a 64-bit unsigned integer (`uint64_t`).
- Default-constructed `UUID()` generates a non-zero 64-bit value seeded from `std::random_device` into `std::mt19937_64` ([`UUID.cpp`](../../engine/core/src/UUID.cpp)).
- Explicit `UUID(uint64_t)` supports deterministic IDs during cloning (`GameObject::Clone()`) and deserialization. `UUID(0)` denotes a null/unassigned handle.
- `std::hash<Elysium::UUID>` allows direct use as keys in `std::unordered_map`.

### O(1) Scene Registry & Safe Handles
- [`Scene`](../../engine/core/include/Scene.hpp) stores entities in both `std::vector<std::shared_ptr<GameObject>> objects` (preserving draw/iteration order) and `std::unordered_map<UUID, std::shared_ptr<GameObject>> m_EntityMap` (providing O(1) lookup and safe subtree deletion):
  - `Scene::GetEntityByUUID(UUID)`
  - `Scene::DestroyEntityByUUID(UUID)` (recursively destroys children, detaches from parent, removes `RigidBody` from `PhysicsWorld`, and erases from map and vector).
- [`EntityHandle<T>`](../../engine/core/include/EntityHandle.hpp) wraps a `UUID` so components and editor commands never hold raw `GameObject*` pointers across frames or scene mutations:
  ```cpp
  Elysium::EntityHandle<GameObject> handle(target->GetUUID());
  if (GameObject *live = handle.Resolve(&scene)) {
    // Safe to access
  }
  ```

---

## 2. Parent-Child Transform Hierarchy

Hierarchy state lives in [`TransformComponent`](../../engine/core/include/TransformComponent.hpp) (embedded in `GameObject::m_Transform`):
- **Hierarchy links**: `UUID ParentHandle` (`0` = root) and `std::vector<UUID> ChildrenHandles`.
- **Local transform**: `position` (`Vec3`), `rotation` (`Quat`), `scale` (`Vec3`).
- **Cached world transform**: `worldMatrix` (`Mat4`), `worldPosition`, `worldRotation`, `worldScale`.

### Parenting & Cycle Prevention (`GameObject::SetParent`)
- Rejects self-parenting (`parentUUID == m_UUID`) and descendant cycles (`IsParentOf(parentUUID)`).
- Detaches from the old parent's `ChildrenHandles`, registers under the new parent, recomputes world matrices down the branch, and calls `SyncTransform()`.

### Bidirectional Synchronization (`UpdateWorldTransform` / `SyncTransform` / `SyncPhysics`)

```text
  Editor / Script edits local transform
         │
         ▼
  GameObject::SyncTransform()
         ├─ Copies position/rotation/scale into m_Transform
         ├─ Resolves parent's worldMatrix (or Identity if root)
         ├─ TransformComponent::UpdateWorldTransform(parentWorldMatrix)
         │     ├─ worldMatrix = parentWorldMatrix * Mat4::TRS(pos, rot, scale)
         │     ├─ Extracts worldPosition, worldRotation, worldScale
         │     └─ Recursively updates all ChildrenHandles + child RigidBodies
         └─ Updates own RigidBody->position, orientation, globalCentroid

  PhysicsWorld::Step(dt) updates RigidBody world pose
         │
         ▼
  GameObject::SyncPhysics()
         ├─ If root: local = rigidBody pose
         ├─ If parented: inverts parent world pos/rot/scale to compute local pos/rot
         └─ Calls UpdateWorldTransform(parentWorldMatrix)
```

In `Scene::Update(float dt)`, `UpdateTransforms()` runs both before component updates and after `SyncPhysics()` so world matrices remain consistent throughout the frame.

---

## 3. Camera Architecture (`CameraComponent` vs. `EditorCamera`)

Elysium strictly decouples **editor navigation cameras** from **runtime gameplay cameras**:

| Camera | Owner | Purpose | Behavior |
|---|---|---|---|
| `EditorCamera` | `EditorContext` | **Scene Viewport** navigation in Edit Mode | Pan (`RMB`/`MMB` drag), Zoom (`5%`–`2000%`), `ViewportToWorld()` unprojection. |
| `GameCamera` | `EditorContext` | **Game Preview** fallback | Default framing (`center`, `viewHeight`, `aspectRatio`) used when no primary camera entity exists. |
| `CameraComponent` + `SceneCamera` | `GameObject` in `Scene` | Runtime/gameplay camera | 2D orthographic projection (`Mat4::Ortho`), `OrthographicSize`, `NearClip`, `FarClip`, `AspectRatio`, `Primary`, `FixedAspectRatio`, `ClearColor`. |

### Runtime Resolution & Viewport Routing
- `Scene::GetPrimaryCameraEntity()` returns the first active entity with a `CameraComponent` where `Primary == true`.
- `Scene::OnViewportResize(width, height)` updates `SetViewportSize(width, height)` on all active `CameraComponent`s whose `FixedAspectRatio` is `false`.
- `Scene::GetPrimaryCameraViewProjection()` computes $VP = P_{\text{ortho}} \times V$ from the primary camera's `GetWorldPosition()` and `GetWorldRotation()`.
- **Edit Mode (`SceneViewportPanel`)**: Renders via `EditorCamera` and draws cyan frustum gizmos for every active `CameraComponent` (`SimpleRenderer::DrawCameraFrustum`).
- **Play Mode (`SceneViewportPanel` & `GamePreviewPanel`)**: Routes rendering through `SceneCamera::CalculateView()` of the primary camera entity in `runtimeScene` (cloned via `Scene::Clone()`), clearing with `ClearColor` and disabling editor gizmos in the viewport.

---

## 4. Undo/Redo Command Pattern (`CommandHistory`)

The undo/redo subsystem ([`Command.hpp`](../../engine/editor/include/Command.hpp), [`CommandHistory.hpp`](../../engine/editor/include/CommandHistory.hpp)) lives in `EditorContext::history`:

- **`ICommand` Interface**: `Execute()`, `Undo()`, `GetName()`.
- **Bounded Stack**: Default `maxDepth = 100` (oldest entries evicted when exceeded). Executing or pushing a new command clears `m_RedoStack`.
- **Simulation Isolation**: Entering Play/Pause/Step locks `CommandHistory` (`SetLocked(true)`) so runtime simulation mutations never pollute the Edit Mode history stack; returning to Edit Mode unlocks it.
- **UUID-Backed Concrete Commands**:
  - `TransformCommand` — Restores local `position`, `rotation`, `scale` and calls `SyncTransform()`.
  - `PropertyChangeCommand<T>` — Generic value command with `std::function<void(GameObject&, const T&)>` setter.
  - `ReparentEntityCommand` — Tracks `childUUID`, `oldParentUUID`, and `newParentUUID`.
  - `CreateEntityCommand` & `DeleteEntityCommand` — Preserves entity instances, components, physics bodies, and hierarchical subtrees on delete/undo.
- **Continuous Drag Coalescing**:
  - `TransformGizmo` captures initial local/world transforms on mouse-down, mutates live at framerate during dragging, and commits a single `TransformCommand` on mouse-up via `PushExecutedCommand()`.
  - `EntityInspectorPanel` uses ImGui `IsItemActivated()` / `IsItemDeactivatedAfterEdit()` hooks to emit one command per slider/input interaction.

---

## 5. 2D Physics Pipeline (`engine/physics/`)

[`PhysicsWorld::Step(float dt, PhysicsStepStats *stats)`](../../engine/physics/src/PhysicsWorld.cpp) executes a five-stage pipeline:

1. **Force Application**: Applies `F = mass * gravity` at each dynamic body's `globalCentroid` (`inverseMass > 0.0f`).
2. **Semi-Implicit Euler Integration** (`RigidBody::Integrate(dt)`): Integrates linear and angular velocities from `forceAccumulator` / `torqueAccumulator`, updates `position` and `orientation`, updates `globalCentroid`, and clears accumulators.
3. **Broadphase (`BroadPhase::GeneratePairs`)**:
   - Inserts each body's `AABB` into a 2D spatial hash grid (`BroadPhase::CELL_SIZE = 4.0f` m; hash `(x * 73856093) ^ (y * 19349663)`).
   - Collects candidate pairs per cell, sorts/deduplicates (`A < B`), and filters with an exact `AABB` vs. `AABB` overlap test.
4. **Narrowphase (`NarrowPhase::ResolveCollision`)**:
   - Performs a bounding-radius early-out (`distSq >= (rA + rB)^2`).
   - Dispatches exact tests by collider shape (`Sphere`, `Box`, convex `Polygon`):
     - `Sphere` vs. `Sphere`: analytical center-distance test.
     - `Sphere` vs. `Box`/`Polygon`: `SAT::TestCirclePolygon` (tests polygon edge normals plus vertex-to-circle-center Voronoi axis).
     - `Box`/`Polygon` vs. `Box`/`Polygon`: `SAT::TestPolygonPolygon` (projects world vertices onto all edge normals, extracts Minimum Translation Vector `normal` and penetration `depth`).
   - `ApplyImpulse()`: applies mass-weighted positional separation, normal impulse with restitution, and clamped Coulomb tangent friction (`combinedFriction = sqrt(a->friction * b->friction)`).
5. **World Boundary Constraints (`PhysicsWorld::ResolveBoundaries`)**: Reflects colliders against an optional oriented bounding box (`boundaryCenter`, `boundaryHalfExtents`, `boundaryRotation`).

> **In-Progress / Collaborator Subsystems**:
> - `engine/scripting/` currently provides the C++ gameplay wrapper (`Entity`, `Script`, `ScriptingWorld`, `ScriptingInput`, `ScriptEngine`). Lua/`sol2` runtime scripting is planned in [`PLAN.md`](../../PLAN.md).
> - YAML scene serialization (`.elyscene`), `EnTT` ECS migration, and batched `Renderer2D` are planned milestones.

---

## 6. Contributor Guidelines

### Precompiled Header (`elypch.hpp`) Rules
1. **First `#include` in `.cpp` files**: Every `.cpp` file inside `engine/` and `app/` must include `"elypch.hpp"` as its **very first** `#include` directive (required by MSVC and consistent across GCC/Clang PCH builds).
2. **Keep headers self-contained**: Never assume `"elypch.hpp"` is included before a `.hpp` file. Every header must `#include` everything it directly uses so tests and external targets compile standalone.
3. **Keep `elypch.hpp` stable**: Only add standard library headers or stable third-party headers to [`engine/core/include/elypch.hpp`](../../engine/core/include/elypch.hpp). Never add rapidly changing engine headers (`Scene.hpp`, `GameObject.hpp`, `EditorLayer.hpp`, `PhysicsWorld.hpp`) to the PCH.

### Zero-Submodule Dependency Policy
- Do **not** add `.gitmodules` or git submodules.
- Small, tightly coupled UI dependencies belong in `extern/` if vendored.
- Larger external SDKs belong in `cmake/platform/platform_dependencies.cmake` using the `ELYSIUM_LIBDIR` -> `find_package` -> `FetchContent` resolution chain.

### File Naming & Directory Conventions
- **Headers**: `PascalCase.hpp` (or `Log.h` for legacy C-style logger macro header) placed in `engine/<module>/include/` (or `engine/editor/include/panels/` for panels, `engine/events/` for events).
- **Sources**: Matching `PascalCase.cpp` placed in `engine/<module>/src/` (or `engine/editor/src/panels/`).
- **Unit Tests**: `<Feature>Test.cpp` in `test/`, registered via `elysium_add_test(...)` in [`CMakeLists.txt`](../../CMakeLists.txt).
- **Compiler Warnings**: Targets compile with `-Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Wcast-align -Wunused -Woverloaded-virtual -Wconversion -Wsign-conversion -Wdouble-promotion` on GCC/Clang and `/W4 /permissive-` on MSVC. Keep changes warning-free.
- **Formatting & Linting**: Run `make format` (`clang-format`) and `make lint` (`clang-tidy`) before opening a PR.
