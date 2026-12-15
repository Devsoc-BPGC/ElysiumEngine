#include "elypch.hpp"
#include "Project.hpp"
#include "ProjectSerializer.hpp"
#include "Scene.hpp"
#include "SceneSerializer.hpp"

namespace Elysium {

std::shared_ptr<Project> Project::s_ActiveProject = nullptr;
static const std::filesystem::path s_EmptyPath;

std::shared_ptr<Project> Project::GetActive() {
  return s_ActiveProject;
}

void Project::SetActive(std::shared_ptr<Project> project) {
  s_ActiveProject = project;
}

std::shared_ptr<Project> Project::NewProject(const std::filesystem::path &projectDirPath,
                                             const std::string &projectName) {
  std::error_code ec;
  std::filesystem::path absDirPath = std::filesystem::absolute(projectDirPath).lexically_normal();

  if (!std::filesystem::exists(absDirPath, ec)) {
    std::filesystem::create_directories(absDirPath, ec);
    if (ec) {
      ELYSIUM_CORE_ERROR("Project::NewProject: Failed to create project directory '{}': {}",
                         absDirPath.string(), ec.message());
      return nullptr;
    }
  }

  // Resolve canonical path
  std::filesystem::path canonicalDir = std::filesystem::canonical(absDirPath, ec);
  if (ec) {
    canonicalDir = absDirPath;
  }

  // Set up project configuration
  ProjectConfig config;
  config.Name = projectName.empty() ? canonicalDir.stem().string() : projectName;
  config.ProjectDirectory = canonicalDir;
  config.AssetDirectory = "Assets";
  config.StartScenePath = "Scenes/Default.elyscene";

  auto project = std::make_shared<Project>(config);

  // Initialize standard folder hierarchy: Assets/, Scenes/
  std::filesystem::path assetsDir = project->GetAssetDirectory();
  std::filesystem::create_directories(assetsDir, ec);

  std::filesystem::path scenesDir = assetsDir / "Scenes";
  std::filesystem::create_directories(scenesDir, ec);

  // Create default start scene if it does not already exist
  const std::filesystem::path defaultScenePath = scenesDir / "Default.elyscene";
  if (!std::filesystem::exists(defaultScenePath, ec)) {
    Scene defaultScene;
    defaultScene.name = "Default";
    defaultScene.physicsWorld.gravity = Vec3(0.0f, 9.81f, 0.0f);
    SceneSerializer sceneSerializer(defaultScene);
    sceneSerializer.Serialize(defaultScenePath);
  }

  // Save the .elyproj file
  std::filesystem::path projectFilePath = canonicalDir / (config.Name + ".elyproj");
  project->GetConfig().ProjectFilePath = projectFilePath;
  ProjectSerializer serializer(project);
  if (!serializer.Serialize(projectFilePath)) {
    ELYSIUM_CORE_ERROR("Project::NewProject: Failed to write project file '{}'",
                       projectFilePath.string());
    return nullptr;
  }

  SetActive(project);
  ELYSIUM_CORE_INFO("Project::NewProject: Successfully initialized project '{}' at '{}'",
                    config.Name, canonicalDir.string());
  return project;
}

std::shared_ptr<Project> Project::LoadProject(const std::filesystem::path &projectFilePath) {
  std::error_code ec;
  std::filesystem::path absFilePath = std::filesystem::absolute(projectFilePath).lexically_normal();

  if (!std::filesystem::exists(absFilePath, ec)) {
    ELYSIUM_CORE_ERROR("Project::LoadProject: Project file not found: '{}'", absFilePath.string());
    return nullptr;
  }

  std::filesystem::path canonicalFilePath = std::filesystem::canonical(absFilePath, ec);
  if (ec) {
    canonicalFilePath = absFilePath;
  }

  auto project = std::make_shared<Project>();
  ProjectSerializer serializer(project);
  if (!serializer.Deserialize(canonicalFilePath)) {
    ELYSIUM_CORE_ERROR("Project::LoadProject: Failed to deserialize project from '{}'",
                       canonicalFilePath.string());
    return nullptr;
  }

  SetActive(project);
  ELYSIUM_CORE_INFO("Project::LoadProject: Loaded project '{}' from '{}'",
                    project->GetConfig().Name, canonicalFilePath.string());
  return project;
}

bool Project::SaveActiveProject() {
  if (!s_ActiveProject) {
    ELYSIUM_CORE_WARN("Project::SaveActiveProject: No active project to save!");
    return false;
  }

  return s_ActiveProject->Save();
}

std::filesystem::path Project::GetStartSceneFileSystemPath() const {
  if (m_Config.StartScenePath.empty()) {
    return {};
  }
  if (m_Config.StartScenePath.is_absolute()) {
    return m_Config.StartScenePath;
  }

  std::error_code ec;
  std::filesystem::path assetRelative = GetAssetDirectory() / m_Config.StartScenePath;
  if (std::filesystem::exists(assetRelative, ec)) {
    return assetRelative;
  }

  std::filesystem::path projectRelative = m_Config.ProjectDirectory / m_Config.StartScenePath;
  if (std::filesystem::exists(projectRelative, ec)) {
    return projectRelative;
  }

  return assetRelative;
}

bool Project::SetStartScene(const std::filesystem::path &scenePath, bool saveProject) {
  if (scenePath.empty()) {
    return false;
  }

  std::error_code ec;
  std::filesystem::path absScene = std::filesystem::absolute(scenePath, ec).lexically_normal();
  std::filesystem::path absAssets = std::filesystem::absolute(GetAssetDirectory(), ec).lexically_normal();
  std::filesystem::path relToAssets = std::filesystem::relative(absScene, absAssets, ec);

  if (!ec && !relToAssets.empty() && relToAssets.generic_string().rfind("..", 0) != 0) {
    m_Config.StartScenePath = relToAssets.generic_string();
  } else {
    m_Config.StartScenePath = scenePath.lexically_normal().generic_string();
  }

  if (saveProject) {
    return Save();
  }
  return true;
}

bool Project::LoadStartScene(Scene &outScene) const {
  const std::filesystem::path startScenePath = GetStartSceneFileSystemPath();
  std::error_code ec;
  if (startScenePath.empty() || !std::filesystem::exists(startScenePath, ec)) {
    ELYSIUM_CORE_WARN("Project::LoadStartScene: Start scene not found: '{}'",
                      startScenePath.string());
    return false;
  }

  SceneSerializer serializer(outScene);
  return serializer.Deserialize(startScenePath);
}

bool Project::Save() {
  std::filesystem::path projectFilePath = m_Config.ProjectFilePath;
  if (projectFilePath.empty()) {
    projectFilePath = m_Config.ProjectDirectory / (m_Config.Name + ".elyproj");
  }
  if (projectFilePath.empty()) {
    ELYSIUM_CORE_ERROR("Project::Save: No project file path configured!");
    return false;
  }

  m_Config.ProjectFilePath = projectFilePath;
  ProjectSerializer serializer(shared_from_this());
  return serializer.Serialize(projectFilePath);
}

bool Project::SaveActiveProject(const std::filesystem::path &projectFilePath) {
  if (!s_ActiveProject) {
    ELYSIUM_CORE_WARN("Project::SaveActiveProject: No active project to save!");
    return false;
  }

  ProjectSerializer serializer(s_ActiveProject);
  return serializer.Serialize(projectFilePath);
}

const std::filesystem::path &Project::GetActiveProjectDirectory() {
  if (s_ActiveProject) {
    return s_ActiveProject->GetProjectDirectory();
  }
  return s_EmptyPath;
}

std::filesystem::path Project::GetActiveAssetDirectory() {
  if (s_ActiveProject) {
    return s_ActiveProject->GetAssetDirectory();
  }
  return s_EmptyPath;
}

std::filesystem::path Project::GetActiveAssetFileSystemPath(const std::filesystem::path &relative) {
  if (s_ActiveProject) {
    return s_ActiveProject->GetAssetFileSystemPath(relative);
  }
  return s_EmptyPath;
}

} // namespace Elysium
