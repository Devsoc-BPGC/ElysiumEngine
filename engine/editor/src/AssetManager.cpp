#include "elypch.hpp"
#include "AssetManager.hpp"
#include "Scene.hpp"
#include "SceneSerializer.hpp"

namespace Elysium {

AssetMetadata AssetManager::s_NullMetadata;
TextureMetadata AssetManager::s_NullTextureMetadata;

AssetType GetAssetTypeFromPath(const std::filesystem::path &path) {
  std::string ext = path.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });

  if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga") {
    return AssetType::Texture;
  }
  if (ext == ".ttf" || ext == ".otf") {
    return AssetType::Font;
  }
  if (ext == ".wav" || ext == ".ogg" || ext == ".flac" || ext == ".mp3") {
    return AssetType::Audio;
  }
  if (ext == ".elyscene" || ext == ".scene") {
    return AssetType::Scene;
  }
  return AssetType::None;
}

AssetManager &AssetManager::Get() {
  static AssetManager instance;
  return instance;
}

void AssetManager::Init(const std::filesystem::path &projectAssetDirectory) {
  std::lock_guard<std::mutex> lock(m_RegistryMutex);
  m_AssetDirectory = projectAssetDirectory;

  if (!std::filesystem::exists(m_AssetDirectory)) {
    std::error_code ec;
    std::filesystem::create_directories(m_AssetDirectory, ec);
    if (ec) {
      ELYSIUM_CORE_WARN("AssetManager: Could not create asset directory '{}': {}",
                        m_AssetDirectory.string(), ec.message());
    }
  }

  // Scan folder to pick up any untracked new files
  m_RegistryMutex.unlock();
  ScanAssetDirectory();
  m_RegistryMutex.lock();

  ELYSIUM_CORE_INFO("AssetManager initialized. Root: '{}', Total registered assets: {}",
                    m_AssetDirectory.string(), m_Registry.size());
}

void AssetManager::Shutdown() {
  ClearCache();

  std::lock_guard<std::mutex> lock(m_RegistryMutex);
  m_Registry.clear();
  m_PathToHandle.clear();
  m_TextureMetadata.clear();
  ELYSIUM_CORE_INFO("AssetManager shutdown complete.");
}

void AssetManager::SetAssetDirectory(const std::filesystem::path &dir) {
  std::lock_guard<std::mutex> lock(m_RegistryMutex);
  m_AssetDirectory = dir;
}

const std::filesystem::path &AssetManager::GetAssetDirectory() const {
  std::lock_guard<std::mutex> lock(m_RegistryMutex);
  return m_AssetDirectory;
}

void AssetManager::ReloadProjectAssets(const std::filesystem::path &projectAssetDirectory) {
  // 1. Flush cache
  ClearCache();

  {
    std::lock_guard<std::mutex> lock(m_RegistryMutex);
    m_Registry.clear();
    m_PathToHandle.clear();
    m_TextureMetadata.clear();
    m_AssetDirectory = projectAssetDirectory;

    std::error_code ec;
    if (!std::filesystem::exists(m_AssetDirectory, ec)) {
      std::filesystem::create_directories(m_AssetDirectory, ec);
    }
  }

  // 3. Scan directory for untracked / new files
  ScanAssetDirectory();

  ELYSIUM_CORE_INFO("AssetManager: Reloaded assets for '{}' (Total registered: {})",
                    projectAssetDirectory.string(), m_Registry.size());
}

std::filesystem::path AssetManager::NormalizePath(const std::filesystem::path &path) const {
  std::filesystem::path p = path.lexically_normal();
  std::string s = p.generic_string();
  return std::filesystem::path(s);
}

std::filesystem::path AssetManager::ResolveFullPathUnlocked(const std::filesystem::path &assetPath) const {
  std::error_code ec;
  std::filesystem::path fullPath = assetPath.is_absolute()
                                       ? assetPath
                                       : (m_AssetDirectory / assetPath);
  if (!std::filesystem::exists(fullPath, ec) && std::filesystem::exists(assetPath, ec)) {
    fullPath = assetPath;
  }
  return fullPath;
}

TextureMetadata &AssetManager::GetOrLoadTextureMetadataUnlocked(AssetHandle handle) const {
  auto regIt = m_Registry.find(handle);
  if (regIt == m_Registry.end() || regIt->second.type != AssetType::Texture) {
    s_NullTextureMetadata = TextureMetadata{};
    return s_NullTextureMetadata;
  }

  auto metaIt = m_TextureMetadata.find(handle);
  if (metaIt != m_TextureMetadata.end()) {
    return metaIt->second;
  }

  TextureMetadata texMeta;
  texMeta.TextureHandle = handle;

  std::filesystem::path fullPath = ResolveFullPathUnlocked(regIt->second.filePath);
  std::filesystem::path sidecarPath = TextureMetadataSerializer::GetMetaPath(fullPath);
  std::error_code ec;
  if (!sidecarPath.empty() && std::filesystem::exists(sidecarPath, ec)) {
    TextureMetadataSerializer::Deserialize(sidecarPath, texMeta);
    texMeta.TextureHandle = handle;
  }

  auto [insertedIt, inserted] = m_TextureMetadata.emplace(handle, std::move(texMeta));
  (void)inserted;
  return insertedIt->second;
}

AssetHandle AssetManager::RegisterAsset(const std::filesystem::path &path,
                                        AssetType type,
                                        AssetHandle desiredHandle) {
  std::lock_guard<std::mutex> lock(m_RegistryMutex);

  std::filesystem::path relPath = path;
  std::error_code ec;
  if (path.is_absolute()) {
    relPath = std::filesystem::relative(path, m_AssetDirectory, ec);
    if (ec) {
      relPath = path;
    }
  } else {
    std::filesystem::path absPath = std::filesystem::absolute(path, ec);
    std::filesystem::path absDir = std::filesystem::absolute(m_AssetDirectory, ec);
    std::filesystem::path candidateRel = std::filesystem::relative(absPath, absDir, ec);
    if (!ec && !candidateRel.empty() && candidateRel.string().rfind("..", 0) != 0) {
      relPath = candidateRel;
    }
  }
  std::string normPath = relPath.generic_string();

  // If already registered, return existing handle
  auto it = m_PathToHandle.find(normPath);
  if (it != m_PathToHandle.end()) {
    return it->second;
  }

  AssetType assetType = (type != AssetType::None) ? type : GetAssetTypeFromPath(relPath);
  AssetHandle handle = desiredHandle;

  std::optional<TextureMetadata> loadedTexMeta;
  if (assetType == AssetType::Texture) {
    std::filesystem::path fullPath = ResolveFullPathUnlocked(relPath);
    if (!std::filesystem::exists(fullPath, ec) && std::filesystem::exists(path, ec)) {
      fullPath = path;
    }
    std::filesystem::path sidecarPath = TextureMetadataSerializer::GetMetaPath(fullPath);
    if (!sidecarPath.empty() && std::filesystem::exists(sidecarPath, ec)) {
      TextureMetadata sidecarMeta;
      if (TextureMetadataSerializer::Deserialize(sidecarPath, sidecarMeta)) {
        if (static_cast<uint64_t>(handle) == 0 &&
            static_cast<uint64_t>(sidecarMeta.TextureHandle) != 0 &&
            m_Registry.find(sidecarMeta.TextureHandle) == m_Registry.end()) {
          handle = sidecarMeta.TextureHandle;
        }
        loadedTexMeta = std::move(sidecarMeta);
      }
    }
  }

  if (static_cast<uint64_t>(handle) == 0) {
    handle = UUID();
  }

  AssetMetadata meta;
  meta.handle = handle;
  meta.type = assetType;
  meta.filePath = relPath;
  meta.isLoaded = false;

  m_Registry[handle] = meta;
  m_PathToHandle[normPath] = handle;

  if (loadedTexMeta.has_value()) {
    loadedTexMeta->TextureHandle = handle;
    m_TextureMetadata[handle] = std::move(*loadedTexMeta);
  }

  ELYSIUM_CORE_TRACE("AssetManager: Registered [{}] '{}' as handle {}",
                     AssetTypeToString(assetType), normPath, static_cast<uint64_t>(handle));
  return handle;
}

bool AssetManager::UnregisterAsset(AssetHandle handle) {
  Unload(handle);

  std::lock_guard<std::mutex> lock(m_RegistryMutex);
  auto it = m_Registry.find(handle);
  if (it == m_Registry.end()) {
    return false;
  }

  m_PathToHandle.erase(it->second.filePath.generic_string());
  m_TextureMetadata.erase(handle);
  m_Registry.erase(it);
  return true;
}

bool AssetManager::HasAsset(AssetHandle handle) const {
  std::lock_guard<std::mutex> lock(m_RegistryMutex);
  return m_Registry.find(handle) != m_Registry.end();
}

bool AssetManager::HasAsset(const std::filesystem::path &path) const {
  std::lock_guard<std::mutex> lock(m_RegistryMutex);
  std::string norm = path.generic_string();
  return m_PathToHandle.find(norm) != m_PathToHandle.end();
}

AssetHandle AssetManager::GetHandleFromPath(const std::filesystem::path &path) const {
  std::lock_guard<std::mutex> lock(m_RegistryMutex);
  std::filesystem::path relPath = path;
  if (path.is_absolute()) {
    std::error_code ec;
    relPath = std::filesystem::relative(path, m_AssetDirectory, ec);
    if (ec) {
      relPath = path;
    }
  }
  auto it = m_PathToHandle.find(relPath.generic_string());
  if (it != m_PathToHandle.end()) {
    return it->second;
  }
  return 0;
}

const AssetMetadata &AssetManager::GetMetadata(AssetHandle handle) const {
  std::lock_guard<std::mutex> lock(m_RegistryMutex);
  auto it = m_Registry.find(handle);
  if (it != m_Registry.end()) {
    return it->second;
  }
  return s_NullMetadata;
}

AssetMetadata &AssetManager::GetMetadata(AssetHandle handle) {
  std::lock_guard<std::mutex> lock(m_RegistryMutex);
  auto it = m_Registry.find(handle);
  if (it != m_Registry.end()) {
    return it->second;
  }
  return s_NullMetadata;
}

TextureMetadata &AssetManager::GetTextureMetadata(AssetHandle handle) {
  std::lock_guard<std::mutex> lock(m_RegistryMutex);
  return GetOrLoadTextureMetadataUnlocked(handle);
}

const TextureMetadata &AssetManager::GetTextureMetadata(AssetHandle handle) const {
  std::lock_guard<std::mutex> lock(m_RegistryMutex);
  auto regIt = m_Registry.find(handle);
  if (regIt == m_Registry.end() || regIt->second.type != AssetType::Texture) {
    static const TextureMetadata s_EmptyTextureMetadata;
    return s_EmptyTextureMetadata;
  }
  return GetOrLoadTextureMetadataUnlocked(handle);
}

bool AssetManager::SaveTextureMetadata(AssetHandle handle) {
  TextureMetadata metaCopy;
  std::filesystem::path fullPath;

  {
    std::lock_guard<std::mutex> cacheLock(m_CacheMutex);
    std::lock_guard<std::mutex> regLock(m_RegistryMutex);

    auto regIt = m_Registry.find(handle);
    if (regIt == m_Registry.end() || regIt->second.type != AssetType::Texture) {
      ELYSIUM_CORE_WARN("AssetManager::SaveTextureMetadata: Texture handle {} not found in registry",
                        static_cast<uint64_t>(handle));
      return false;
    }

    TextureMetadata &texMeta = GetOrLoadTextureMetadataUnlocked(handle);
    texMeta.TextureHandle = handle;
    metaCopy = texMeta;
    fullPath = ResolveFullPathUnlocked(regIt->second.filePath);

    auto cacheIt = m_TextureCache.find(handle);
    if (cacheIt != m_TextureCache.end() && cacheIt->second) {
      cacheIt->second->setSmooth(texMeta.FilterSmooth);
    }
  }

  return TextureMetadataSerializer::SerializeForTexture(metaCopy, fullPath);
}

bool AssetManager::SaveTextureMetadata(AssetHandle handle, const TextureMetadata &metadata) {
  {
    std::lock_guard<std::mutex> cacheLock(m_CacheMutex);
    std::lock_guard<std::mutex> regLock(m_RegistryMutex);

    auto regIt = m_Registry.find(handle);
    if (regIt == m_Registry.end() || regIt->second.type != AssetType::Texture) {
      ELYSIUM_CORE_WARN("AssetManager::SaveTextureMetadata: Texture handle {} not found in registry",
                        static_cast<uint64_t>(handle));
      return false;
    }

    TextureMetadata stored = metadata;
    stored.TextureHandle = handle;
    m_TextureMetadata[handle] = std::move(stored);
  }

  return SaveTextureMetadata(handle);
}

void AssetManager::ApplyTextureMetadata(AssetHandle handle) {
  std::lock_guard<std::mutex> cacheLock(m_CacheMutex);
  std::lock_guard<std::mutex> regLock(m_RegistryMutex);

  auto regIt = m_Registry.find(handle);
  if (regIt == m_Registry.end() || regIt->second.type != AssetType::Texture) {
    return;
  }

  const TextureMetadata &texMeta = GetOrLoadTextureMetadataUnlocked(handle);
  auto cacheIt = m_TextureCache.find(handle);
  if (cacheIt != m_TextureCache.end() && cacheIt->second) {
    cacheIt->second->setSmooth(texMeta.FilterSmooth);
  }
}

void AssetManager::ScanAssetDirectory() {
  std::filesystem::path root;
  {
    std::lock_guard<std::mutex> lock(m_RegistryMutex);
    root = m_AssetDirectory;
  }

  if (!std::filesystem::exists(root)) {
    return;
  }

  std::error_code ec;
  for (const auto &entry : std::filesystem::recursive_directory_iterator(root, ec)) {
    if (entry.is_regular_file()) {
      std::filesystem::path p = entry.path();
      std::string ext = p.extension().string();
      std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
      });
      if (p.filename() == "assets.meta" || ext == ".meta" || ext == ".elymeta") {
        continue;
      }
      AssetType type = GetAssetTypeFromPath(p);
      if (type != AssetType::None) {
        RegisterAsset(p, type);
      }
    }
  }
}

std::vector<AssetItem> AssetManager::GetAssetsByType(AssetType type) const {
  std::lock_guard<std::mutex> lock(m_RegistryMutex);
  std::vector<AssetItem> items;
  items.reserve(m_Registry.size());

  for (const auto &[handle, meta] : m_Registry) {
    if (type == AssetType::None || meta.type == type) {
      AssetItem item;
      item.handle = handle;
      item.type = meta.type;
      item.relativePath = meta.filePath;
      item.filename = meta.filePath.filename().string();
      items.push_back(std::move(item));
    }
  }

  std::sort(items.begin(), items.end(), [](const AssetItem &a, const AssetItem &b) {
    return a.filename < b.filename;
  });

  return items;
}

void AssetManager::Unload(AssetHandle handle) {
  std::lock_guard<std::mutex> lock(m_CacheMutex);
  m_TextureCache.erase(handle);
  m_FontCache.erase(handle);
  m_AudioCache.erase(handle);
  m_SceneCache.erase(handle);

  std::lock_guard<std::mutex> regLock(m_RegistryMutex);
  auto it = m_Registry.find(handle);
  if (it != m_Registry.end()) {
    it->second.isLoaded = false;
  }
}

void AssetManager::ClearCache() {
  std::lock_guard<std::mutex> lock(m_CacheMutex);
  m_TextureCache.clear();
  m_FontCache.clear();
  m_AudioCache.clear();
  m_SceneCache.clear();

  std::lock_guard<std::mutex> regLock(m_RegistryMutex);
  for (auto &[handle, meta] : m_Registry) {
    meta.isLoaded = false;
  }
  ELYSIUM_CORE_INFO("AssetManager: Cleared all loaded memory caches.");
}

// -----------------------------------------------------------------------------
// Specializations for Load<T>(AssetHandle)
// -----------------------------------------------------------------------------

template <>
std::shared_ptr<sf::Texture> AssetManager::Load<sf::Texture>(AssetHandle handle) {
  {
    std::lock_guard<std::mutex> lock(m_CacheMutex);
    auto it = m_TextureCache.find(handle);
    if (it != m_TextureCache.end()) {
      return it->second;
    }
  }

  std::filesystem::path fullPath;
  bool filterSmooth = false;
  {
    std::lock_guard<std::mutex> lock(m_RegistryMutex);
    auto it = m_Registry.find(handle);
    if (it == m_Registry.end()) {
      ELYSIUM_CORE_WARN("AssetManager: Texture handle {} not found in registry",
                        static_cast<uint64_t>(handle));
      return nullptr;
    }
    fullPath = ResolveFullPathUnlocked(it->second.filePath);
    const TextureMetadata &texMeta = GetOrLoadTextureMetadataUnlocked(handle);
    filterSmooth = texMeta.FilterSmooth;
  }

  auto texture = std::make_shared<sf::Texture>();
  if (!texture->loadFromFile(fullPath)) {
    ELYSIUM_CORE_ERROR("AssetManager: Failed to load sf::Texture from '{}'",
                       fullPath.string());
    return nullptr;
  }

  texture->setSmooth(filterSmooth);

  {
    std::lock_guard<std::mutex> lock(m_CacheMutex);
    m_TextureCache[handle] = texture;
  }
  {
    std::lock_guard<std::mutex> lock(m_RegistryMutex);
    m_Registry[handle].isLoaded = true;
  }
  ELYSIUM_CORE_INFO("AssetManager: Loaded sf::Texture from '{}'", fullPath.string());
  return texture;
}

template <>
std::shared_ptr<sf::Font> AssetManager::Load<sf::Font>(AssetHandle handle) {
  {
    std::lock_guard<std::mutex> lock(m_CacheMutex);
    auto it = m_FontCache.find(handle);
    if (it != m_FontCache.end()) {
      return it->second;
    }
  }

  std::filesystem::path fullPath;
  {
    std::lock_guard<std::mutex> lock(m_RegistryMutex);
    auto it = m_Registry.find(handle);
    if (it == m_Registry.end()) {
      ELYSIUM_CORE_WARN("AssetManager: Font handle {} not found in registry",
                        static_cast<uint64_t>(handle));
      return nullptr;
    }
    fullPath = it->second.filePath.is_absolute()
                   ? it->second.filePath
                   : (m_AssetDirectory / it->second.filePath);
    if (!std::filesystem::exists(fullPath) && std::filesystem::exists(it->second.filePath)) {
      fullPath = it->second.filePath;
    }
  }

  auto font = std::make_shared<sf::Font>();
  if (!font->openFromFile(fullPath)) {
    ELYSIUM_CORE_ERROR("AssetManager: Failed to open sf::Font from '{}'",
                       fullPath.string());
    return nullptr;
  }

  {
    std::lock_guard<std::mutex> lock(m_CacheMutex);
    m_FontCache[handle] = font;
  }
  {
    std::lock_guard<std::mutex> lock(m_RegistryMutex);
    m_Registry[handle].isLoaded = true;
  }
  ELYSIUM_CORE_INFO("AssetManager: Loaded sf::Font from '{}'", fullPath.string());
  return font;
}

template <>
std::shared_ptr<sf::SoundBuffer> AssetManager::Load<sf::SoundBuffer>(AssetHandle handle) {
  {
    std::lock_guard<std::mutex> lock(m_CacheMutex);
    auto it = m_AudioCache.find(handle);
    if (it != m_AudioCache.end()) {
      return it->second;
    }
  }

  std::filesystem::path fullPath;
  {
    std::lock_guard<std::mutex> lock(m_RegistryMutex);
    auto it = m_Registry.find(handle);
    if (it == m_Registry.end()) {
      ELYSIUM_CORE_WARN("AssetManager: Audio handle {} not found in registry",
                        static_cast<uint64_t>(handle));
      return nullptr;
    }
    fullPath = it->second.filePath.is_absolute()
                   ? it->second.filePath
                   : (m_AssetDirectory / it->second.filePath);
    if (!std::filesystem::exists(fullPath) && std::filesystem::exists(it->second.filePath)) {
      fullPath = it->second.filePath;
    }
  }

  auto buffer = std::make_shared<sf::SoundBuffer>();
  if (!buffer->loadFromFile(fullPath)) {
    ELYSIUM_CORE_ERROR("AssetManager: Failed to load sf::SoundBuffer from '{}'",
                       fullPath.string());
    return nullptr;
  }

  {
    std::lock_guard<std::mutex> lock(m_CacheMutex);
    m_AudioCache[handle] = buffer;
  }
  {
    std::lock_guard<std::mutex> lock(m_RegistryMutex);
    m_Registry[handle].isLoaded = true;
  }
  ELYSIUM_CORE_INFO("AssetManager: Loaded sf::SoundBuffer from '{}'", fullPath.string());
  return buffer;
}

template <>
std::shared_ptr<Scene> AssetManager::Load<Scene>(AssetHandle handle) {
  {
    std::lock_guard<std::mutex> lock(m_CacheMutex);
    auto it = m_SceneCache.find(handle);
    if (it != m_SceneCache.end()) {
      return it->second;
    }
  }

  std::filesystem::path fullPath;
  {
    std::lock_guard<std::mutex> lock(m_RegistryMutex);
    auto it = m_Registry.find(handle);
    if (it == m_Registry.end()) {
      return nullptr;
    }
    fullPath = it->second.filePath.is_absolute()
                   ? it->second.filePath
                   : (m_AssetDirectory / it->second.filePath);
    if (!std::filesystem::exists(fullPath) && std::filesystem::exists(it->second.filePath)) {
      fullPath = it->second.filePath;
    }
  }

  auto scene = std::make_shared<Scene>();
  SceneSerializer serializer(*scene);
  if (!serializer.Deserialize(fullPath)) {
    ELYSIUM_CORE_ERROR("AssetManager: Failed to deserialize Scene from '{}'",
                       fullPath.string());
    return nullptr;
  }
  {
    std::lock_guard<std::mutex> lock(m_CacheMutex);
    m_SceneCache[handle] = scene;
  }
  {
    std::lock_guard<std::mutex> lock(m_RegistryMutex);
    m_Registry[handle].isLoaded = true;
  }
  ELYSIUM_CORE_INFO("AssetManager: Loaded Scene from '{}'", fullPath.string());
  return scene;
}

bool AssetManager::IsTextureFile(const std::filesystem::path &path) {
  std::string ext = path.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp");
}

AssetHandle AssetManager::GetOrCreateAssetHandle(const std::filesystem::path &path) {
  auto &am = AssetManager::Get();
  if (am.HasAsset(path)) {
    return am.GetHandleFromPath(path);
  }
  return am.RegisterAsset(path, AssetType::Texture);
}

} // namespace Elysium
