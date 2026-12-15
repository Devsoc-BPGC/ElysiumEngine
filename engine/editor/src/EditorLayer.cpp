#include "elypch.hpp"
#include "EditorLayer.hpp"
#include <cstring>
#include "Application.hpp"
#include "AssetManager.hpp"
#include "AssetPickerModal.hpp"
#include "Collider.hpp"
#include "EditorLogSink.hpp"
#include "FileDialog.hpp"
#include "Project.hpp"
#include "ScriptingWorld.hpp"
#include "panels/ConsolePanel.hpp"
#include "panels/ContentBrowserPanel.hpp"
#include "panels/EntityInspectorPanel.hpp"
#include "panels/GamePreviewPanel.hpp"
#include "panels/SceneHierarchyPanel.hpp"
#include "panels/SceneViewportPanel.hpp"
#include "panels/StatsPanel.hpp"
#include "panels/ToolbarPanel.hpp"
#include "SpriteEditorPanel.hpp"
#include <imgui-SFML.h>
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#endif
#include <imgui_internal.h>
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
#include "AudioSourceComponent.hpp"
#include "CameraComponent.hpp"
#include "Command.hpp"
#include "EditorHotkeys.hpp"
#include "ProjectSerializer.hpp"
#include "SceneSerializer.hpp"
#include "SpriteRenderer.hpp"

namespace Elysium {

namespace {
constexpr float EditorUiScale = 1.25f;
constexpr float EditorFontSize = 20.0f;
constexpr char EditorFontPath[] = "assets/fonts/Roboto-Medium.ttf";
constexpr unsigned int ProjectHubWindowWidth = 820;
constexpr unsigned int ProjectHubWindowHeight = 520;
constexpr unsigned int WorkspaceWindowWidth = 1280;
constexpr unsigned int WorkspaceWindowHeight = 720;

ImFont *LoadEditorFont(ImFontAtlas *fonts) {
  std::error_code error;
  if (!std::filesystem::exists(EditorFontPath, error))
    return nullptr;

  return fonts->AddFontFromFileTTF(EditorFontPath, EditorFontSize);
}
}

EditorLayer::EditorLayer() : Layer("EditorLayer") {
  // Configure default scene
  m_scene.physicsWorld.gravity = Vec3(0.0f, 9.81f, 0.0f);
}

EditorLayer::~EditorLayer() {
  if (m_isInitialized) {
    Shutdown();
  }
}

void EditorLayer::OnAttach() {
  if (!m_isInitialized) {
    m_scene.Clear();
    m_scene.physicsWorld.boundaryRotation = 0.0f;
    m_context.selectedEntity = nullptr;
    m_context.drawBoundaryBox = false;
    m_appWindow = &Application::Get().GetWindow();
    m_window = &m_appWindow->GetNativeWindow();
    Init(*m_window);
  }
}

void EditorLayer::OnDetach() { Shutdown(); }

bool EditorLayer::InitImGui(sf::RenderWindow &window) {
  if (!ImGui::SFML::Init(window)) {
    ELYSIUM_CORE_ERROR("Failed to initialize ImGui-SFML");
    return false;
  }

  ImGuiIO &io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  if (ImFont *font = LoadEditorFont(io.Fonts)) {
    io.FontDefault = font;
    if (!ImGui::SFML::UpdateFontTexture())
      ELYSIUM_CORE_WARN("Failed to update the editor font texture");
  } else {
    ELYSIUM_CORE_WARN("Bundled editor font is unavailable; using the default ImGui font");
  }

  if (m_mode == EditorMode::Workspace) {
    if (auto project = Project::GetActive()) {
      m_ImGuiIniPath = (project->GetProjectDirectory() / "imgui.ini").string();
      io.IniFilename = m_ImGuiIniPath.c_str();
      if (std::filesystem::exists(m_ImGuiIniPath)) {
        ImGui::LoadIniSettingsFromDisk(m_ImGuiIniPath.c_str());
      } else {
        m_ResetLayoutScheduled = true;
      }
    } else {
      m_ImGuiIniPath.clear();
      io.IniFilename = nullptr;
    }
  } else {
    m_ImGuiIniPath.clear();
    io.IniFilename = nullptr;
  }

  ApplyModernDarkTheme();
  return true;
}

void EditorLayer::Init(sf::RenderWindow &window) {
  if (m_isInitialized)
    return;

  m_window = &window;

  // Initialize Project / Asset Registry only when a project is active
  if (auto project = Project::GetActive()) {
    m_mode = EditorMode::Workspace;
    AssetManager::Get().Init(project->GetAssetDirectory());
  } else {
    m_mode = EditorMode::ProjectHub;
    if (m_window) {
      m_window->setTitle("Elysium Game Engine — Project Hub");
    }
  }

  if (!InitImGui(window)) {
    return;
  }

  // Hook custom memory log sink into spdlog once
  if (!m_logSinkAttached) {
    auto sink = GetEditorLogSink();
    if (Log::GetCoreLogger()) {
      Log::GetCoreLogger()->sinks().push_back(sink);
    }
    if (Log::GetClientLogger()) {
      Log::GetClientLogger()->sinks().push_back(sink);
    }
    m_logSinkAttached = true;
  }

  // Load Recent Projects registry & initialize Project Hub panel
  m_recentProjects.Load();
  ProjectHubCallbacks hubCallbacks;
  hubCallbacks.onOpenProject = [this](const std::filesystem::path &path,
                                      std::string &outError) {
    return OpenProject(path, &outError);
  };
  hubCallbacks.onCreateProject = [this](const NewProjectRequest &request,
                                        std::string &outError) {
    return CreateNewProject(request, &outError);
  };
  m_projectHubPanel =
      std::make_unique<ProjectHubPanel>(m_recentProjects, std::move(hubCallbacks));

  // Instantiate standard editor panels
  m_toolbar = &AddPanel<ToolbarPanel>();
  m_sceneViewport = &AddPanel<SceneViewportPanel>();
  m_gamePreview = &AddPanel<GamePreviewPanel>();
  auto &sceneHierarchy = AddPanel<SceneHierarchyPanel>();
  auto &inspector = AddPanel<EntityInspectorPanel>();
  m_contentBrowser = &AddPanel<ContentBrowserPanel>();
  auto &console = AddPanel<ConsolePanel>();
  auto &stats = AddPanel<StatsPanel>();
  m_spriteEditor = &AddPanel<SpriteEditorPanel>();

  // Configure panel visibility flags:
  // Open by default: Toolbar, Viewport, Game Preview, Hierarchy, Content
  // Browser, Console, Inspector
  m_toolbar->isOpen = true;
  m_sceneViewport->isOpen = true;
  m_gamePreview->isOpen = true;
  sceneHierarchy.isOpen = true;
  m_contentBrowser->isOpen = true;
  console.isOpen = true;
  inspector.isOpen = true;

  // Closed / Hidden by default: Stats & Profiler, Sprite Editor
  stats.isOpen = false;
  m_spriteEditor->isOpen = false;

  m_context.onOpenSpriteEditor = [this](uint64_t rawHandle) {
    m_context.openSpriteEditorRequested = false;
    if (m_spriteEditor && rawHandle != 0) {
      m_spriteEditor->Open(AssetHandle(rawHandle));
    }
  };

  m_context.onOpenScene = [this](const std::filesystem::path &scenePath) {
    m_context.pendingOpenScenePath = scenePath;
    m_context.openSceneRequested = true;
  };

  // If active project has no existing imgui.ini or no project active, schedule programmatic default layout
  if (auto project = Project::GetActive()) {
    std::filesystem::path iniFile = project->GetProjectDirectory() / "imgui.ini";
    if (!std::filesystem::exists(iniFile)) {
      m_ResetLayoutScheduled = true;
    }
  } else {
    m_ResetLayoutScheduled = true;
  }

  m_isInitialized = true;
  ELYSIUM_CORE_INFO("Elysium EditorLayer attached ({})",
                    m_mode == EditorMode::ProjectHub ? "ProjectHub" : "Workspace");
}

void EditorLayer::OnUpdate(Timestep ts) {
  m_lastDt = ts.GetSeconds();

  if (m_mode == EditorMode::ProjectHub) {
    return;
  }

  // Entering Play/Step snapshots the Edit scene to YAML; returning to Edit
  // deserializes the snapshot back into m_scene and re-resolves selection.
  if (m_context.playState != ScenePlayState::Edit && !m_InPlaySession) {
    OnScenePlay();
  } else if (m_context.playState == ScenePlayState::Edit && m_InPlaySession) {
    OnSceneStop();
  }
  m_context.runtimeScene = nullptr;

  sf::Clock updateTimer;
  if (m_context.playState == ScenePlayState::Play) {
    m_scene.Update(ts.GetSeconds());
  } else if (m_context.playState == ScenePlayState::Step) {
    m_scene.Update(1.0f / 60.0f);
    m_context.playState = ScenePlayState::Pause;
  }

  float updateMs = updateTimer.getElapsedTime().asSeconds() * 1000.0f;
  m_context.stats.updateTimeMs = updateMs;
  m_context.stats.physicsTimeMs = updateMs * 0.75f;

  m_context.stats.entityCount = static_cast<uint32_t>(m_scene.objects.size());
  m_context.stats.frameTimeMs = ts.GetMilliseconds();
  m_context.stats.fps =
      (ts.GetSeconds() > 0.0001f) ? (1.0f / ts.GetSeconds()) : 60.0f;
  m_context.stats.drawCalls = m_renderer.drawCalls;
}

void EditorLayer::OnImGuiRender() {
  if (!m_isInitialized || !m_window)
    return;

  sf::Clock renderTimer;

  ImGui::SFML::Update(*m_window, sf::seconds(m_lastDt));

  if (m_mode == EditorMode::ProjectHub) {
    if (m_projectHubPanel) {
      m_projectHubPanel->OnImGuiRender();
    }
    ImGui::SFML::Render(*m_window);
    ApplyPendingWindowReconfigure();
    return;
  }

  SetupDockSpace();
  RenderMenuBar(m_scene);
  ImGui::End();

  // Handle transition out of Workspace triggered during RenderMenuBar
  if (m_mode != EditorMode::Workspace) {
    ImGui::SFML::Render(*m_window);
    ApplyPendingWindowReconfigure();
    return;
  }

  // The Toolbar opens along with the Game Preview, whether at startup, from
  // the View menu or when Play reopens it
  const bool gamePreviewOpen = m_gamePreview && m_gamePreview->isOpen;
  if (gamePreviewOpen && !m_gamePreviewWasOpen && m_toolbar)
    m_toolbar->isOpen = true;
  m_gamePreviewWasOpen = gamePreviewOpen;

  if (m_context.openSpriteEditorRequested) {
    m_context.openSpriteEditorRequested = false;
    if (m_spriteEditor && m_context.spriteEditorTargetHandle != 0) {
      m_spriteEditor->Open(AssetHandle(m_context.spriteEditorTargetHandle));
    }
  }

  for (auto &panel : m_panels) {
    if (panel->isOpen) {
      panel->OnImGuiRender(m_context, m_scene, m_renderer);
    }
  }

  if (m_context.openSceneRequested) {
    m_context.openSceneRequested = false;
    std::filesystem::path sceneToOpen = std::move(m_context.pendingOpenScenePath);
    m_context.pendingOpenScenePath.clear();
    if (!sceneToOpen.empty()) {
      OpenScene(sceneToOpen);
    }
  }

  RenderProjectModals();
  AssetPickerModal::Draw();

  ImGui::SFML::Render(*m_window);
  ApplyPendingWindowReconfigure();

  m_context.stats.renderTimeMs =
      renderTimer.getElapsedTime().asSeconds() * 1000.0f;
}

void EditorLayer::OnEvent(Event &event) {
  if (m_mode == EditorMode::ProjectHub) {
    return;
  }
  EventDispatcher dispatcher(event);
  dispatcher.Dispatch<KeyPressedEvent>(
      [this](KeyPressedEvent &e) { return OnKeyPressed(e); });
}

bool EditorLayer::OnKeyPressed(KeyPressedEvent &e) {
  ImGuiIO &io = ImGui::GetIO();
  if (io.WantTextInput)
    return false;
  if (m_spriteEditor && m_spriteEditor->isOpen && m_spriteEditor->IsFocused())
    return false;

  bool isCtrl = sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LControl) ||
                sf::Keyboard::isKeyPressed(sf::Keyboard::Key::RControl);
  bool isShift = sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LShift) ||
                 sf::Keyboard::isKeyPressed(sf::Keyboard::Key::RShift);

  // New Scene: Ctrl+N
  if (m_context.playState == ScenePlayState::Edit && isCtrl && !isShift &&
      e.GetKeyCode() == sf::Keyboard::Key::N) {
    NewScene();
    return true;
  }

  // Open Scene: Ctrl+O
  if (m_context.playState == ScenePlayState::Edit && isCtrl && !isShift &&
      e.GetKeyCode() == sf::Keyboard::Key::O) {
    OpenSceneDialog();
    return true;
  }

  // Save Scene: Ctrl+S
  if (m_context.playState == ScenePlayState::Edit && isCtrl && !isShift &&
      e.GetKeyCode() == sf::Keyboard::Key::S) {
    SaveScene();
    return true;
  }

  // Save Scene As: Ctrl+Shift+S
  if (m_context.playState == ScenePlayState::Edit && isCtrl && isShift &&
      e.GetKeyCode() == sf::Keyboard::Key::S) {
    SaveSceneAs();
    return true;
  }

  // Undo: Ctrl+Z (without Shift)
  if (m_context.playState == ScenePlayState::Edit && isCtrl && !isShift &&
      e.GetKeyCode() == Hotkeys::Undo) {
    if (m_context.history.CanUndo()) {
      std::string name = m_context.history.GetUndoCommandName();
      m_context.history.Undo();
      ELYSIUM_INFO("Undo: {}", name);
    }
    return true;
  }

  // Redo: Ctrl+Y or Ctrl+Shift+Z
  if (m_context.playState == ScenePlayState::Edit && isCtrl &&
      ((!isShift && e.GetKeyCode() == Hotkeys::Redo) ||
       (isShift && e.GetKeyCode() == Hotkeys::Undo))) {
    if (m_context.history.CanRedo()) {
      std::string name = m_context.history.GetRedoCommandName();
      m_context.history.Redo();
      ELYSIUM_INFO("Redo: {}", name);
    }
    return true;
  }

  // Space: Toggle Play / Pause
  if (e.GetKeyCode() == Hotkeys::TogglePlayPause) {
    if (m_context.playState == ScenePlayState::Play) {
      m_context.playState = ScenePlayState::Pause;
      ELYSIUM_INFO("Editor: Paused");
    } else {
      m_context.playState = ScenePlayState::Play;
      ELYSIUM_INFO("Editor: Playing");
    }
    return true;
  }

  // 'F': Focus camera on selected entity
  if (e.GetKeyCode() == Hotkeys::FocusCamera && m_context.selectedEntity) {
    m_context.camera.center.x = m_context.selectedEntity->position.x;
    m_context.camera.center.y = m_context.selectedEntity->position.y;
    ELYSIUM_INFO("Editor Camera focused on: {}",
                 m_context.selectedEntity->name);
    return true;
  }

  // Delete: Delete selected entity
  if (e.GetKeyCode() == Hotkeys::DeleteEntity && m_context.selectedEntity &&
      m_context.playState == ScenePlayState::Edit) {
    m_context.history.ExecuteCommand(
        std::make_unique<DeleteEntityCommand>(m_scene, m_context.selectedEntity));
    m_context.selectedEntity = nullptr;
    return true;
  }

  // 'G': Move / Grab Gizmo
  if (!isCtrl && e.GetKeyCode() == Hotkeys::GizmoTranslate) {
    m_context.gizmoOperation = GizmoOperation::Translate;
    ELYSIUM_INFO("Gizmo Tool: Move (Translate)");
    return true;
  }

  // 'R': Rotate Gizmo
  if (!isCtrl && e.GetKeyCode() == Hotkeys::GizmoRotate) {
    m_context.gizmoOperation = GizmoOperation::Rotate;
    ELYSIUM_INFO("Gizmo Tool: Rotate");
    return true;
  }

  // 'S': Scale Gizmo (only when Ctrl is not held, so Ctrl+S remains Save Scene)
  if (!isCtrl && e.GetKeyCode() == Hotkeys::GizmoScale) {
    m_context.gizmoOperation = GizmoOperation::Scale;
    ELYSIUM_INFO("Gizmo Tool: Scale");
    return true;
  }

  // 'W': Toggle World / Local coordinate space
  if (!isCtrl && e.GetKeyCode() == Hotkeys::GizmoToggleMode) {
    m_context.gizmoMode = (m_context.gizmoMode == GizmoMode::World)
                              ? GizmoMode::Local
                              : GizmoMode::World;
    ELYSIUM_INFO("Gizmo Mode: {}", (m_context.gizmoMode == GizmoMode::World ? "World" : "Local"));
    return true;
  }

  // 'E': Toggle Snapping
  if (!isCtrl && e.GetKeyCode() == Hotkeys::GizmoToggleSnap) {
    m_context.ToggleSnap();
    ELYSIUM_INFO("Gizmo Snapping: {}", (m_context.SnapEnabled ? "Enabled" : "Disabled"));
    return true;
  }

  return false;
}

std::filesystem::path EditorLayer::GetDefaultScenesDirectory() const {
  if (auto project = Project::GetActive()) {
    std::error_code ec;
    const std::filesystem::path scenesDir =
        project->GetAssetDirectory() / "Scenes";
    if (std::filesystem::exists(scenesDir, ec)) {
      return scenesDir;
    }
    const std::filesystem::path assetsDir = project->GetAssetDirectory();
    if (std::filesystem::exists(assetsDir, ec)) {
      return assetsDir;
    }
    return project->GetProjectDirectory();
  }
  return std::filesystem::current_path();
}

void EditorLayer::NewScene() {
  if (m_InPlaySession) {
    m_context.playState = ScenePlayState::Edit;
    OnSceneStop();
  }

  m_scene.Clear();
  m_scene.name = "Untitled";
  m_scene.physicsWorld.gravity = Vec3(0.0f, 9.81f, 0.0f);
  m_scene.physicsWorld.boundaryCenter = Vec3(8.0f, 6.0f, 0.0f);
  m_scene.physicsWorld.boundaryHalfExtents = Vec3(5.0f, 5.0f, 0.0f);
  m_scene.physicsWorld.boundaryRotation = 0.0f;

  m_CurrentScenePath.clear();
  m_EditorSceneSnapshot.clear();
  m_context.selectedEntity = nullptr;
  m_context.history.Clear();
  SetActiveScene(&m_scene);
  ELYSIUM_INFO("New Scene created");
}

bool EditorLayer::OpenScene(const std::filesystem::path &filepath) {
  if (filepath.empty()) {
    return false;
  }

  if (m_InPlaySession) {
    m_context.playState = ScenePlayState::Edit;
    OnSceneStop();
  }

  SceneSerializer serializer(m_scene);
  if (!serializer.Deserialize(filepath)) {
    ELYSIUM_ERROR("Editor: Failed to open scene '{}'", filepath.string());
    return false;
  }

  m_CurrentScenePath = filepath;
  m_EditorSceneSnapshot.clear();
  m_context.selectedEntity = nullptr;
  m_context.history.Clear();
  SetActiveScene(&m_scene);
  ELYSIUM_INFO("Opened Scene: {}", filepath.string());
  return true;
}

void EditorLayer::OpenSceneDialog() {
  const std::vector<FileDialogFilter> filters = {
      {"Elysium Scene (*.elyscene)", "*.elyscene"}};
  auto selectedFile = FileDialog::OpenFile(
      "Open Elysium Scene", GetDefaultScenesDirectory(), filters);
  if (selectedFile.has_value()) {
    OpenScene(*selectedFile);
  }
}

bool EditorLayer::SaveSceneToPath(const std::filesystem::path &filepath) {
  if (filepath.empty()) {
    return false;
  }

  std::filesystem::path targetPath = filepath;
  if (targetPath.extension() != ".elyscene") {
    targetPath += ".elyscene";
  }

  if (m_scene.name.empty() || m_scene.name == "Untitled") {
    m_scene.name = targetPath.stem().string();
  }

  SceneSerializer serializer(m_scene);
  if (!serializer.Serialize(targetPath)) {
    ELYSIUM_ERROR("Editor: Failed to save scene to '{}'", targetPath.string());
    return false;
  }

  m_CurrentScenePath = targetPath;
  AssetManager::Get().RegisterAsset(targetPath, AssetType::Scene);
  if (auto project = Project::GetActive()) {
    if (project->GetConfig().StartScenePath.empty()) {
      project->SetStartScene(targetPath, true);
    }
  }

  ELYSIUM_INFO("Scene saved to '{}'", targetPath.string());
  return true;
}

bool EditorLayer::SaveScene() {
  if (!m_CurrentScenePath.empty()) {
    return SaveSceneToPath(m_CurrentScenePath);
  }
  return SaveSceneAs();
}

bool EditorLayer::SaveSceneAs() {
  std::filesystem::path defaultPath = m_CurrentScenePath;
  if (defaultPath.empty()) {
    const std::string baseName =
        (m_scene.name.empty() ? std::string("Untitled") : m_scene.name) +
        ".elyscene";
    defaultPath = GetDefaultScenesDirectory() / baseName;
  }

  const std::vector<FileDialogFilter> filters = {
      {"Elysium Scene (*.elyscene)", "*.elyscene"}};
  auto selectedFile =
      FileDialog::SaveFile("Save Elysium Scene As", defaultPath, filters);
  if (!selectedFile.has_value()) {
    return false;
  }

  return SaveSceneToPath(*selectedFile);
}

void EditorLayer::OnScenePlay() {
  SceneSerializer serializer(m_scene);
  m_EditorSceneSnapshot = serializer.SerializeToString();
  m_InPlaySession = true;
  m_context.history.SetLocked(true);
  m_activeSceneBeforePlay = GetActiveScene();
  SetActiveScene(&m_scene);
  m_context.runtimeScene = nullptr;

  if (m_gamePreview) {
    m_gamePreview->isOpen = true;
    m_gamePreview->RequestFocus();
  }
}

void EditorLayer::OnSceneStop() {
  const UUID selectedUUID =
      m_context.selectedEntity ? m_context.selectedEntity->GetUUID() : UUID(0);
  m_context.selectedEntity = nullptr;

  if (!m_EditorSceneSnapshot.empty()) {
    SceneSerializer serializer(m_scene);
    if (!serializer.DeserializeFromString(m_EditorSceneSnapshot)) {
      ELYSIUM_ERROR("Editor: Failed to restore pre-play scene snapshot!");
    }
  }
  m_EditorSceneSnapshot.clear();

  if (selectedUUID != 0) {
    auto it = m_scene.m_EntityMap.find(selectedUUID);
    if (it != m_scene.m_EntityMap.end()) {
      m_context.selectedEntity = it->second;
    }
  }

  SetActiveScene(m_activeSceneBeforePlay ? m_activeSceneBeforePlay : &m_scene);
  m_activeSceneBeforePlay = nullptr;
  m_context.runtimeScene = nullptr;
  m_InPlaySession = false;
  m_context.history.SetLocked(false);
}

void EditorLayer::ResetWorkspaceScene() {
  m_InPlaySession = false;
  m_EditorSceneSnapshot.clear();
  m_CurrentScenePath.clear();
  m_context.openSceneRequested = false;
  m_context.pendingOpenScenePath.clear();
  m_activeSceneBeforePlay = nullptr;
  m_context.runtimeScene = nullptr;
  m_context.playState = ScenePlayState::Edit;
  m_context.history.SetLocked(false);
  m_context.history.Clear();
  m_context.selectedEntity = nullptr;
  m_context.camera.Reset();
  m_context.gameCamera.Reset();

  m_scene.Clear();
  m_scene.name = "Untitled";
  m_scene.physicsWorld.gravity = Vec3(0.0f, 9.81f, 0.0f);
  m_scene.physicsWorld.boundaryRotation = 0.0f;
  SetActiveScene(&m_scene);
}

void EditorLayer::ApplyPendingWindowReconfigure() {
  if (m_PendingWindowMode == PendingWindowMode::None) {
    return;
  }

  const PendingWindowMode targetMode = m_PendingWindowMode;
  m_PendingWindowMode = PendingWindowMode::None;

  Window &appWindow = Application::Get().GetWindow();
  // Ensure the SFML window no longer references ImGui-SFML's cursors before Shutdown() frees them
  appWindow.ResetMouseCursor();
  ImGui::SFML::Shutdown();
  if (targetMode == PendingWindowMode::Workspace) {
    std::string title = "Elysium Game Engine — Editor";
    if (auto project = Project::GetActive()) {
      const auto &config = project->GetConfig();
      title = "Elysium Game Engine — " + config.Name + " [" +
              config.ProjectDirectory.string() + "]";
    }
    appWindow.Reconfigure(WorkspaceWindowWidth, WorkspaceWindowHeight, title,
                          true);
  } else if (targetMode == PendingWindowMode::ProjectHub) {
    appWindow.Reconfigure(ProjectHubWindowWidth, ProjectHubWindowHeight,
                          "Elysium Game Engine — Project Hub", false);
  }

  m_window = &appWindow.GetNativeWindow();
  InitImGui(*m_window);
}

bool EditorLayer::OpenProject(const std::filesystem::path &projectFilePath,
                              std::string *outError) {
  std::error_code ec;
  if (projectFilePath.empty() ||
      !std::filesystem::exists(projectFilePath, ec) ||
      !std::filesystem::is_regular_file(projectFilePath, ec)) {
    const std::string msg =
        "Project file does not exist: '" + projectFilePath.string() + "'";
    if (outError) {
      *outError = msg;
    }
    ELYSIUM_ERROR("Editor: {}", msg);
    return false;
  }

  auto project = Project::LoadProject(projectFilePath);
  if (!project) {
    const std::string msg =
        "Failed to load project from '" + projectFilePath.string() + "'";
    if (outError) {
      *outError = msg;
    }
    ELYSIUM_ERROR("Editor: {}", msg);
    return false;
  }

  ResetWorkspaceScene();

  const std::filesystem::path resolvedFilePath =
      project->GetConfig().ProjectFilePath.empty()
          ? projectFilePath
          : project->GetConfig().ProjectFilePath;
  m_recentProjects.AddOrUpdateProject(project->GetConfig().Name,
                                      resolvedFilePath);

  const bool needsWindowTileReconfigure =
      !Application::Get().GetWindow().IsResizable();
  m_mode = EditorMode::Workspace;
  OnProjectLoaded();
  if (needsWindowTileReconfigure) {
    m_PendingWindowMode = PendingWindowMode::Workspace;
  }
  return true;
}

bool EditorLayer::CreateNewProject(const NewProjectRequest &request,
                                   std::string *outError) {
  if (!ProjectHubPanel::IsValidProjectName(request.projectName)) {
    if (outError) {
      *outError = "Invalid project name.";
    }
    return false;
  }
  if (request.baseDirectory.empty()) {
    if (outError) {
      *outError = "Base directory cannot be empty.";
    }
    return false;
  }

  std::error_code ec;
  const std::filesystem::path projectDir =
      std::filesystem::absolute(request.baseDirectory / request.projectName, ec)
          .lexically_normal();
  if (ec) {
    if (outError) {
      *outError = "Failed to resolve project directory: " + ec.message();
    }
    return false;
  }

  std::filesystem::create_directories(projectDir, ec);
  if (ec) {
    if (outError) {
      *outError = "Failed to create project directory: " + ec.message();
    }
    return false;
  }

  std::filesystem::path canonicalDir = std::filesystem::canonical(projectDir, ec);
  if (ec) {
    canonicalDir = projectDir;
  }

  const std::filesystem::path assetsDir = canonicalDir / "Assets";
  const std::filesystem::path scenesDir = assetsDir / "Scenes";
  const std::filesystem::path texturesDir = assetsDir / "Textures";
  const std::filesystem::path audioDir = assetsDir / "Audio";
  const std::filesystem::path scriptsDir = assetsDir / "Scripts";

  for (const auto &subDir :
       {assetsDir, scenesDir, texturesDir, audioDir, scriptsDir}) {
    std::filesystem::create_directories(subDir, ec);
    if (ec) {
      if (outError) {
        *outError = "Failed to create folder '" + subDir.string() +
                    "': " + ec.message();
      }
      return false;
    }
  }

  ResetWorkspaceScene();

  // Write default Main.elyscene using SceneSerializer
  const std::filesystem::path mainScenePath = scenesDir / "Main.elyscene";
  {
    Scene initialScene;
    initialScene.name = "Main";
    initialScene.physicsWorld.gravity = Vec3(0.0f, 9.81f, 0.0f);
    SceneSerializer sceneSerializer(initialScene);
    if (!sceneSerializer.Serialize(mainScenePath)) {
      if (outError) {
        *outError = "Failed to write default scene '" + mainScenePath.string() +
                    "'";
      }
      return false;
    }
  }

  // Build ProjectConfig & serialize .elyproj
  ProjectConfig config;
  config.Name = request.projectName;
  config.ProjectDirectory = canonicalDir;
  config.ProjectFilePath = canonicalDir / (config.Name + ".elyproj");
  config.AssetDirectory = "Assets";
  config.StartScenePath = "Scenes/Main.elyscene";

  auto project = std::make_shared<Project>(config);
  ProjectSerializer serializer(project);
  if (!serializer.Serialize(config.ProjectFilePath)) {
    if (outError) {
      *outError = "Failed to write project file '" +
                  config.ProjectFilePath.string() + "'";
    }
    return false;
  }

  Project::SetActive(project);
  m_recentProjects.AddOrUpdateProject(config.Name, config.ProjectFilePath);

  const bool needsWindowTileReconfigure =
      !Application::Get().GetWindow().IsResizable();
  m_mode = EditorMode::Workspace;
  OnProjectLoaded();
  if (needsWindowTileReconfigure) {
    m_PendingWindowMode = PendingWindowMode::Workspace;
  }
  return true;
}

void EditorLayer::SwitchToProjectHub() {
  if (m_mode == EditorMode::ProjectHub) {
    return;
  }

  // Save current project's docking layout before unloading
  if (Project::GetActive() && !m_ImGuiIniPath.empty()) {
    ImGui::SaveIniSettingsToDisk(m_ImGuiIniPath.c_str());
  }

  AssetPickerModal::Close();
  m_ShowNewProjectModal = false;
  m_ShowOpenProjectModal = false;

  ResetWorkspaceScene();
  if (m_contentBrowser) {
    m_contentBrowser->SetRootDirectory({});
  }
  if (m_spriteEditor) {
    m_spriteEditor->ClearTarget();
  }
  AssetManager::Get().Shutdown();
  Project::SetActive(nullptr);

  m_ImGuiIniPath.clear();
  ImGui::GetIO().IniFilename = nullptr;

  m_recentProjects.Load();
  if (m_projectHubPanel) {
    m_projectHubPanel->ClearErrorMessage();
  }

  m_mode = EditorMode::ProjectHub;
  if (Application::Get().GetWindow().IsResizable()) {
    m_PendingWindowMode = PendingWindowMode::ProjectHub;
  } else if (m_window) {
    m_window->setTitle("Elysium Game Engine — Project Hub");
  }
  ELYSIUM_INFO("Editor: Returned to Project Hub");
}

void EditorLayer::OnProjectLoaded() {
  auto project = Project::GetActive();
  if (!project) return;

  const auto &config = project->GetConfig();
  std::filesystem::path assetsDir = project->GetAssetDirectory();

  // 1. Reload Asset Manager with project asset directory
  if (m_spriteEditor) {
    m_spriteEditor->ClearTarget();
  }
  AssetManager::Get().ReloadProjectAssets(assetsDir);
  m_context.history.Clear();

  // 2. Update window title
  if (m_window) {
    m_window->setTitle("Elysium Game Engine — " + config.Name + " [" + config.ProjectDirectory.string() + "]");
  }

  // 3. Update ImGui layout persistence to project directory and reload docking states immediately
  m_ImGuiIniPath = (project->GetProjectDirectory() / "imgui.ini").string();
  ImGuiIO &io = ImGui::GetIO();
  io.IniFilename = m_ImGuiIniPath.c_str();

  if (std::filesystem::exists(m_ImGuiIniPath)) {
    ImGui::LoadIniSettingsFromDisk(m_ImGuiIniPath.c_str());
  } else {
    m_ResetLayoutScheduled = true;
  }

  // 4. Automatically load StartScene if configured and present on disk
  std::error_code ec;
  const std::filesystem::path startScenePath = project->GetStartSceneFileSystemPath();
  if (!startScenePath.empty() && std::filesystem::exists(startScenePath, ec)) {
    OpenScene(startScenePath);
  }

  ELYSIUM_INFO("Editor: Switched to Project '{}' ({})", config.Name, config.ProjectDirectory.string());
}

void EditorLayer::ResetLayout() {
  const ImGuiViewport *viewport = ImGui::GetMainViewport();
  ImGuiID dockspace_id = ImGui::GetID("ElysiumEditorDockSpace");

  ImGui::DockBuilderRemoveNode(dockspace_id); // Clear existing layout
  ImGui::DockBuilderAddNode(dockspace_id, ImGuiDockNodeFlags_DockSpace);
  ImGui::DockBuilderSetNodeSize(dockspace_id, viewport->Size);

  // Split main dockspace: Right (Inspector) vs Main Region
  ImGuiID dock_main_id = dockspace_id;
  ImGuiID dock_right_id =
      ImGui::DockBuilderSplitNode(dock_main_id, ImGuiDir_Right, 0.25f, nullptr, &dock_main_id);

  // Split Main Region: Bottom (Console) vs Center/Left Region
  ImGuiID dock_bottom_id =
      ImGui::DockBuilderSplitNode(dock_main_id, ImGuiDir_Down, 0.25f, nullptr, &dock_main_id);

  // Split Center/Left Region: Left Column vs Center Viewport
  ImGuiID dock_left_id =
      ImGui::DockBuilderSplitNode(dock_main_id, ImGuiDir_Left, 0.25f, nullptr, &dock_main_id);

  // Split Left Column: Top Left (Hierarchy) vs Bottom Left (Content Browser)
  ImGuiID dock_top_left_id =
      ImGui::DockBuilderSplitNode(dock_left_id, ImGuiDir_Up, 0.50f, nullptr, &dock_left_id);

  // Split Center Viewport: a strip on top just tall enough for the Toolbar's
  // buttons and its vertical padding
  const float toolbarHeight = ImGui::GetFrameHeight() + 2.0f * 6.0f;
  const float centerHeight = ImGui::DockBuilderGetNode(dock_main_id)->Size.y;
  ImGuiID dock_toolbar_id = ImGui::DockBuilderSplitNode(
      dock_main_id, ImGuiDir_Up, toolbarHeight / std::max(centerHeight, toolbarHeight),
      nullptr, &dock_main_id);
  // No tab bar, and nothing else can be docked into it
  ImGui::DockBuilderGetNode(dock_toolbar_id)->LocalFlags |=
      ImGuiDockNodeFlags_NoTabBar | ImGuiDockNodeFlags_NoDockingOverMe;

  // Dock panels to respective IDs by exact window title strings
  ImGui::DockBuilderDockWindow("##Toolbar", dock_toolbar_id);
  ImGui::DockBuilderDockWindow("Scene Viewport", dock_main_id);
  ImGui::DockBuilderDockWindow("Game Preview", dock_main_id); // as a second tab
  ImGui::DockBuilderDockWindow("Scene Hierarchy", dock_top_left_id);
  ImGui::DockBuilderDockWindow("Content Browser", dock_left_id);
  ImGui::DockBuilderDockWindow("Console", dock_bottom_id);
  ImGui::DockBuilderDockWindow("Entity Inspector", dock_right_id);

  ImGui::DockBuilderFinish(dockspace_id);

  // Configure panel visibility flags:
  // Open: Toolbar, Viewport, Game Preview, Hierarchy, Content Browser,
  // Console, Inspector
  // Closed / Hidden: Stats & Profiler, and auxiliary panels
  for (auto &panel : m_panels) {
    if (panel->name == "Toolbar" ||
        panel->name == "Scene Viewport" ||
        panel->name == "Game Preview" ||
        panel->name == "Scene Hierarchy" ||
        panel->name == "Content Browser" ||
        panel->name == "Console" ||
        panel->name == "Entity Inspector") {
      panel->isOpen = true;
    } else {
      panel->isOpen = false;
    }
  }

  // The Scene Viewport and Game Preview share a node; show the Scene Viewport
  if (m_sceneViewport)
    m_sceneViewport->RequestFocus();

  ELYSIUM_CORE_INFO("Editor: Reset layout to default workspace configuration");
}

void EditorLayer::SetupDockSpace() {
  const ImGuiViewport *viewport = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(viewport->WorkPos);
  ImGui::SetNextWindowSize(viewport->WorkSize);
  ImGui::SetNextWindowViewport(viewport->ID);

  ImGuiWindowFlags windowFlags =
      ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoDocking |
      ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
      ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
      ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;

  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));

  std::string hostWindowName = "ElysiumDockSpaceHost";
  if (auto project = Project::GetActive()) {
    hostWindowName += " - " + project->GetConfig().Name;
  }

  ImGui::Begin(hostWindowName.c_str(), nullptr, windowFlags);
  ImGui::PopStyleVar(3);

  ImGuiID dockspaceId = ImGui::GetID("ElysiumEditorDockSpace");
  ImGui::DockSpace(dockspaceId, ImVec2(0.0f, 0.0f), ImGuiDockNodeFlags_None);

  if (m_ResetLayoutScheduled) {
    ResetLayout();
    m_ResetLayoutScheduled = false;
  }
}

void EditorLayer::NewProjectDialog() {
  std::filesystem::path defaultDir = std::filesystem::current_path();
  if (auto proj = Project::GetActive()) {
    defaultDir = proj->GetProjectDirectory().parent_path();
  }

  auto selectedFolder = FileDialog::SelectFolder("Select Project Root Directory", defaultDir);
  if (selectedFolder.has_value()) {
    std::filesystem::path folderPath = *selectedFolder;
    std::string projName = folderPath.filename().string();
    if (projName.empty()) {
      projName = "NewProject";
    }

    auto project = Project::NewProject(folderPath, projName);
    if (project) {
      ResetWorkspaceScene();
      m_recentProjects.AddOrUpdateProject(project->GetConfig().Name,
                                          project->GetConfig().ProjectFilePath);
      m_mode = EditorMode::Workspace;
      OnProjectLoaded();
    } else {
      ELYSIUM_ERROR("Failed to create new project at '{}'", folderPath.string());
    }
  }
}

void EditorLayer::OpenProjectDialog() {
  std::filesystem::path defaultDir = std::filesystem::current_path();
  if (auto proj = Project::GetActive()) {
    defaultDir = proj->GetProjectDirectory();
  }

  std::vector<FileDialogFilter> filters = {
      {"Elysium Project (*.elyproj)", "*.elyproj"}};

  auto selectedFile = FileDialog::OpenFile("Open Elysium Project", defaultDir, filters);
  if (selectedFile.has_value()) {
    OpenProject(*selectedFile);
  }
}

void EditorLayer::RenderMenuBar(Scene &scene) {
  if (ImGui::BeginMenuBar()) {
    // 1. File Menu
    if (ImGui::BeginMenu("File")) {
      if (ImGui::MenuItem("New Project...", "Ctrl+Shift+N")) {
        NewProjectDialog();
      }
      if (ImGui::MenuItem("Open Project...", "Ctrl+Shift+O")) {
        OpenProjectDialog();
      }
      if (ImGui::MenuItem("Save Project", nullptr, false, Project::GetActive() != nullptr)) {
        Project::SaveActiveProject();
        ELYSIUM_INFO("Project and Manifest saved");
      }
      if (ImGui::MenuItem("Switch Project / Project Hub")) {
        SwitchToProjectHub();
      }
      ImGui::Separator();

      const bool isEditMode = (m_context.playState == ScenePlayState::Edit);
      if (ImGui::MenuItem("New Scene", "Ctrl+N", false, isEditMode)) {
        NewScene();
      }
      if (ImGui::MenuItem("Open Scene...", "Ctrl+O", false, isEditMode)) {
        OpenSceneDialog();
      }
      if (ImGui::MenuItem("Save Scene", "Ctrl+S", false, isEditMode)) {
        SaveScene();
      }
      if (ImGui::MenuItem("Save Scene As...", "Ctrl+Shift+S", false, isEditMode)) {
        SaveSceneAs();
      }
      if (ImGui::MenuItem("Set as Start Scene", nullptr, false,
                          isEditMode && Project::GetActive() != nullptr)) {
        if (m_CurrentScenePath.empty()) {
          SaveSceneAs();
        }
        if (!m_CurrentScenePath.empty()) {
          if (auto project = Project::GetActive()) {
            project->SetStartScene(m_CurrentScenePath, true);
            ELYSIUM_INFO("Updated project StartScene to '{}'",
                         project->GetConfig().StartScenePath.generic_string());
          }
        }
      }
      ImGui::Separator();
      if (ImGui::MenuItem("Exit", "Alt+F4")) {
        Application::Get().Close();
      }
      ImGui::EndMenu();
    }

    // 2. Edit Menu
    if (ImGui::BeginMenu("Edit")) {
      bool canUndo = (m_context.playState == ScenePlayState::Edit) && m_context.history.CanUndo();
      bool canRedo = (m_context.playState == ScenePlayState::Edit) && m_context.history.CanRedo();

      std::string undoLabel = canUndo ? ("Undo " + m_context.history.GetUndoCommandName()) : "Undo";
      std::string redoLabel = canRedo ? ("Redo " + m_context.history.GetRedoCommandName()) : "Redo";

      if (ImGui::MenuItem(undoLabel.c_str(), "Ctrl+Z", false, canUndo)) {
        std::string name = m_context.history.GetUndoCommandName();
        m_context.history.Undo();
        ELYSIUM_INFO("Undo: {}", name);
      }
      if (ImGui::MenuItem(redoLabel.c_str(), "Ctrl+Y", false, canRedo)) {
        std::string name = m_context.history.GetRedoCommandName();
        m_context.history.Redo();
        ELYSIUM_INFO("Redo: {}", name);
      }
      ImGui::Separator();
      bool hasSelection = (m_context.selectedEntity != nullptr);
      if (ImGui::MenuItem("Delete Selected Entity", "Del", false,
                          hasSelection && m_context.playState == ScenePlayState::Edit)) {
        if (m_context.selectedEntity) {
          m_context.history.ExecuteCommand(
              std::make_unique<DeleteEntityCommand>(scene, m_context.selectedEntity));
          m_context.selectedEntity = nullptr;
        }
      }
      if (ImGui::MenuItem("Deselect", nullptr, false, hasSelection)) {
        m_context.selectedEntity = nullptr;
      }
      ImGui::EndMenu();
    }

    // 3. Scene Menu
    if (ImGui::BeginMenu("Scene")) {
      if (ImGui::MenuItem("Play Simulation", "Space",
                          m_context.playState == ScenePlayState::Play)) {
        m_context.playState = ScenePlayState::Play;
      }
      if (ImGui::MenuItem("Pause Simulation", nullptr,
                          m_context.playState == ScenePlayState::Pause)) {
        m_context.playState = ScenePlayState::Pause;
      }
      if (ImGui::MenuItem("Single Frame Step", "Ctrl+Right")) {
        m_context.playState = ScenePlayState::Step;
      }
      ImGui::Separator();
      if (ImGui::MenuItem("Reset Camera View")) {
        m_context.camera.Reset();
      }
      if (ImGui::MenuItem("Clear All Objects")) {
        scene.Clear();
        scene.physicsWorld.boundaryRotation = 0.0f;
        m_context.selectedEntity = nullptr;
        m_context.history.Clear();
        ELYSIUM_INFO("Scene cleared");
      }
      ImGui::EndMenu();
    }

    // 4. Entities Menu
    if (ImGui::BeginMenu("Entities")) {
      if (ImGui::MenuItem("Create Empty Entity")) {
        auto entity = std::make_shared<GameObject>("Empty Entity");
        entity->position =
            Vec3(m_context.camera.center.x, m_context.camera.center.y, 0.0f);
        scene.AddGameObject(entity);
        m_context.selectedEntity = entity;
      }
      if (ImGui::MenuItem("Create Rigid Body")) {
        auto entity = std::make_shared<GameObject>("Rigid Body");
        entity->position =
            Vec3(m_context.camera.center.x, m_context.camera.center.y, 0.0f);
        entity->CreateRigidBody();
        scene.AddGameObject(entity);
        m_context.selectedEntity = entity;
      }
      if (ImGui::MenuItem("Create Audio Source")) {
        auto entity = std::make_shared<GameObject>("Audio Source");
        entity->position =
            Vec3(m_context.camera.center.x, m_context.camera.center.y, 0.0f);
        entity->AddComponent<AudioSourceComponent>();
        scene.AddGameObject(entity);
        m_context.selectedEntity = entity;
        ELYSIUM_INFO("Added AudioSourceComponent to entity: {}", entity->GetComponent<AudioSourceComponent>() != nullptr);
      }
      if (ImGui::MenuItem("Create Camera")) {
        auto entity = std::make_shared<GameObject>("Camera");
        entity->position =
            Vec3(m_context.camera.center.x, m_context.camera.center.y, 0.0f);
        entity->AddComponent<CameraComponent>();
        scene.AddGameObject(entity);
        m_context.selectedEntity = entity;
        ELYSIUM_INFO("Created Camera entity: {}", entity->name);
      }
      ImGui::EndMenu();
    }

    // 5. View Menu
    if (ImGui::BeginMenu("View")) {
      for (auto &panel : m_panels) {
        ImGui::MenuItem(panel->name.c_str(), nullptr, &panel->isOpen);
      }
      ImGui::Separator();
      if (ImGui::MenuItem("Reset Layout")) {
        ResetLayout();
      }
      ImGui::EndMenu();
    }

    // 6. Options Menu
    if (ImGui::BeginMenu("Options")) {
      if (ImGui::BeginMenu("Theme")) {
        if (ImGui::MenuItem("Elysium Dark")) {
          ApplyModernDarkTheme();
        }
        if (ImGui::MenuItem("ImGui Classic")) {
          ImGui::GetStyle() = ImGuiStyle();
          ImGui::StyleColorsClassic();
          ImGui::GetStyle().ScaleAllSizes(EditorUiScale);
        }
        if (ImGui::MenuItem("ImGui Light")) {
          ImGui::GetStyle() = ImGuiStyle();
          ImGui::StyleColorsLight();
          ImGui::GetStyle().ScaleAllSizes(EditorUiScale);
        }
        ImGui::EndMenu();
      }
      ImGui::Separator();
      bool snapMenu = m_context.SnapEnabled;
      if (ImGui::MenuItem("Snap to Grid", "E", &snapMenu)) {
        m_context.SetSnapEnabled(snapMenu);
      }
      ImGui::MenuItem("Show Reference Grid", nullptr, &m_context.ShowGrid);
      ImGui::MenuItem("Show Origin Axes", nullptr, &m_context.ShowAxes);
      ImGui::Separator();
      ImGui::MenuItem("Show Debug Grid", nullptr, &m_context.drawDebugGrid);
      ImGui::MenuItem("Show Colliders", nullptr,
                      &m_context.drawPhysicsColliders);
      ImGui::MenuItem("Show AABBs", nullptr, &m_context.drawAABBs);
      ImGui::MenuItem("Show World Boundary", nullptr, &m_context.drawBoundaryBox);
      ImGui::EndMenu();
    }

    ImGui::EndMenuBar();
  }
}

void EditorLayer::RenderProjectModals() {
  // 1. New Project Modal Dialog
  if (m_ShowNewProjectModal) {
    ImGui::OpenPopup("New Project");
  }

  ImVec2 center = ImGui::GetMainViewport()->GetCenter();
  ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(520.0f, 220.0f), ImGuiCond_Appearing);

  if (ImGui::BeginPopupModal("New Project", &m_ShowNewProjectModal, ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::Text("Create a new Elysium Engine project.");
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::InputText("Project Name", m_NewProjectNameBuffer, sizeof(m_NewProjectNameBuffer));

    // Update default path suggestion if user modifies name
    if (ImGui::IsItemDeactivatedAfterEdit()) {
      std::string suggestedPath = "projects/" + std::string(m_NewProjectNameBuffer);
      std::strncpy(m_NewProjectPathBuffer, suggestedPath.c_str(), sizeof(m_NewProjectPathBuffer) - 1);
    }

    ImGui::InputText("Directory", m_NewProjectPathBuffer, sizeof(m_NewProjectPathBuffer));
    ImGui::SameLine();
    if (ImGui::Button("Browse...##NewDir")) {
      auto sel = FileDialog::SelectFolder("Select Directory for Project", m_NewProjectPathBuffer);
      if (sel.has_value()) {
        std::strncpy(m_NewProjectPathBuffer, sel->string().c_str(), sizeof(m_NewProjectPathBuffer) - 1);
      }
    }
    ImGui::TextDisabled("Structure: <Directory>/Assets, <Directory>/Assets/Scenes, assets.meta");

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (ImGui::Button("Create", ImVec2(120.0f, 0.0f))) {
      std::filesystem::path dirPath = m_NewProjectPathBuffer;
      std::string name = m_NewProjectNameBuffer;

      auto project = Project::NewProject(dirPath, name);
      if (project) {
        ResetWorkspaceScene();
        m_recentProjects.AddOrUpdateProject(project->GetConfig().Name,
                                            project->GetConfig().ProjectFilePath);
        m_mode = EditorMode::Workspace;
        OnProjectLoaded();
      }
      m_ShowNewProjectModal = false;
      ImGui::CloseCurrentPopup();
    }

    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))) {
      m_ShowNewProjectModal = false;
      ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
  }

  // 2. Open Project Modal Dialog
  if (m_ShowOpenProjectModal) {
    ImGui::OpenPopup("Open Project");
  }

  ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(560.0f, 240.0f), ImGuiCond_Appearing);

  if (ImGui::BeginPopupModal("Open Project", &m_ShowOpenProjectModal, ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::Text("Enter or browse for an existing .elyproj file:");
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::InputText("Project File (.elyproj)", m_OpenProjectPathBuffer, sizeof(m_OpenProjectPathBuffer));
    ImGui::SameLine();
    if (ImGui::Button("Browse...##OpenFile")) {
      auto sel = FileDialog::OpenFile("Open Project File", "", {{"Elysium Project (*.elyproj)", "*.elyproj"}});
      if (sel.has_value()) {
        std::strncpy(m_OpenProjectPathBuffer, sel->string().c_str(), sizeof(m_OpenProjectPathBuffer) - 1);
      }
    }

    // Display available projects found in working directory or subdirectories
    ImGui::Spacing();
    ImGui::TextDisabled("Quick Select Found Projects:");
    std::error_code ec;
    int foundCount = 0;
    for (const auto &entry : std::filesystem::recursive_directory_iterator(".", ec)) {
      if (entry.is_regular_file() && entry.path().extension() == ".elyproj") {
        std::string pStr = entry.path().lexically_normal().string();
        if (ImGui::SmallButton(pStr.c_str())) {
          std::strncpy(m_OpenProjectPathBuffer, pStr.c_str(), sizeof(m_OpenProjectPathBuffer) - 1);
        }
        foundCount++;
        if (foundCount >= 5) break;
      }
    }
    if (foundCount == 0) {
      ImGui::TextDisabled("  (No .elyproj files discovered in working directory)");
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (ImGui::Button("Open", ImVec2(120.0f, 0.0f))) {
      std::filesystem::path projPath = m_OpenProjectPathBuffer;
      OpenProject(projPath);
      m_ShowOpenProjectModal = false;
      ImGui::CloseCurrentPopup();
    }

    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))) {
      m_ShowOpenProjectModal = false;
      ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
  }
}

void EditorLayer::Shutdown() {
  if (!m_isInitialized)
    return;

  AssetManager::Get().Shutdown();
  m_panels.clear();
  m_toolbar = nullptr;
  m_sceneViewport = nullptr;
  m_gamePreview = nullptr;
  m_contentBrowser = nullptr;
  m_spriteEditor = nullptr;
  m_projectHubPanel.reset();
  if (m_InPlaySession) {
    SetActiveScene(m_activeSceneBeforePlay);
    m_InPlaySession = false;
  }
  m_EditorSceneSnapshot.clear();
  m_activeSceneBeforePlay = nullptr;
  m_context.runtimeScene = nullptr;
  if (m_appWindow) {
    m_appWindow->ResetMouseCursor();
  }
  ImGui::SFML::Shutdown();
  m_isInitialized = false;
  m_window = nullptr;
  m_appWindow = nullptr;
  ELYSIUM_CORE_INFO("Elysium EditorLayer detached");
}

void EditorLayer::ApplyModernDarkTheme() {
  ImGuiStyle &style = ImGui::GetStyle();
  style = ImGuiStyle();
  style.WindowRounding = 5.0f;
  style.ChildRounding = 4.0f;
  style.FrameRounding = 3.0f;
  style.PopupRounding = 4.0f;
  style.ScrollbarRounding = 4.0f;
  style.GrabRounding = 3.0f;
  style.TabRounding = 4.0f;

  style.WindowBorderSize = 1.0f;
  style.FrameBorderSize = 0.5f;
  style.PopupBorderSize = 1.0f;

  ImVec4 *colors = style.Colors;
  colors[ImGuiCol_Text] = ImVec4(0.92f, 0.92f, 0.94f, 1.00f);
  colors[ImGuiCol_TextDisabled] = ImVec4(0.50f, 0.52f, 0.58f, 1.00f);
  colors[ImGuiCol_WindowBg] = ImVec4(0.12f, 0.12f, 0.14f, 1.00f);
  colors[ImGuiCol_ChildBg] = ImVec4(0.10f, 0.10f, 0.12f, 0.50f);
  colors[ImGuiCol_PopupBg] = ImVec4(0.14f, 0.14f, 0.16f, 0.98f);
  colors[ImGuiCol_Border] = ImVec4(0.25f, 0.26f, 0.30f, 0.60f);
  colors[ImGuiCol_BorderShadow] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
  colors[ImGuiCol_FrameBg] = ImVec4(0.18f, 0.18f, 0.22f, 1.00f);
  colors[ImGuiCol_FrameBgHovered] = ImVec4(0.24f, 0.25f, 0.30f, 1.00f);
  colors[ImGuiCol_FrameBgActive] = ImVec4(0.28f, 0.30f, 0.36f, 1.00f);
  colors[ImGuiCol_TitleBg] = ImVec4(0.10f, 0.10f, 0.12f, 1.00f);
  colors[ImGuiCol_TitleBgActive] = ImVec4(0.15f, 0.16f, 0.20f, 1.00f);
  colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.10f, 0.10f, 0.12f, 0.60f);
  colors[ImGuiCol_MenuBarBg] = ImVec4(0.14f, 0.14f, 0.17f, 1.00f);
  colors[ImGuiCol_ScrollbarBg] = ImVec4(0.10f, 0.10f, 0.12f, 0.60f);
  colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.26f, 0.28f, 0.34f, 1.00f);
  colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.34f, 0.36f, 0.44f, 1.00f);
  colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.40f, 0.44f, 0.54f, 1.00f);
  colors[ImGuiCol_CheckMark] = ImVec4(0.35f, 0.65f, 1.00f, 1.00f);
  colors[ImGuiCol_SliderGrab] = ImVec4(0.35f, 0.65f, 1.00f, 1.00f);
  colors[ImGuiCol_SliderGrabActive] = ImVec4(0.45f, 0.75f, 1.00f, 1.00f);
  colors[ImGuiCol_Button] = ImVec4(0.20f, 0.22f, 0.28f, 1.00f);
  colors[ImGuiCol_ButtonHovered] = ImVec4(0.28f, 0.32f, 0.40f, 1.00f);
  colors[ImGuiCol_ButtonActive] = ImVec4(0.35f, 0.42f, 0.55f, 1.00f);
  colors[ImGuiCol_Header] = ImVec4(0.20f, 0.22f, 0.28f, 1.00f);
  colors[ImGuiCol_HeaderHovered] = ImVec4(0.26f, 0.30f, 0.38f, 1.00f);
  colors[ImGuiCol_HeaderActive] = ImVec4(0.32f, 0.38f, 0.48f, 1.00f);
  colors[ImGuiCol_Separator] = ImVec4(0.25f, 0.26f, 0.30f, 0.60f);
  colors[ImGuiCol_SeparatorHovered] = ImVec4(0.35f, 0.40f, 0.50f, 1.00f);
  colors[ImGuiCol_SeparatorActive] = ImVec4(0.45f, 0.55f, 0.70f, 1.00f);
  colors[ImGuiCol_Tab] = ImVec4(0.14f, 0.14f, 0.18f, 1.00f);
  colors[ImGuiCol_TabHovered] = ImVec4(0.24f, 0.28f, 0.36f, 1.00f);
  colors[ImGuiCol_TabActive] = ImVec4(0.20f, 0.24f, 0.32f, 1.00f);
  colors[ImGuiCol_TabUnfocused] = ImVec4(0.12f, 0.12f, 0.15f, 1.00f);
  colors[ImGuiCol_TabUnfocusedActive] = ImVec4(0.16f, 0.18f, 0.24f, 1.00f);
  colors[ImGuiCol_DockingPreview] = ImVec4(0.35f, 0.65f, 1.00f, 0.70f);
  colors[ImGuiCol_DockingEmptyBg] = ImVec4(0.10f, 0.10f, 0.12f, 1.00f);
  style.ScaleAllSizes(EditorUiScale);
}

} // namespace Elysium
