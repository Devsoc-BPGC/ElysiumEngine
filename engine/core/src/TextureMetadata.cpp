#include "elypch.hpp"
#include "TextureMetadata.hpp"
#include <array>
#include <cctype>
#include <iomanip>

namespace Elysium {

namespace {

std::string Trim(std::string_view sv) {
  size_t first = sv.find_first_not_of(" \t\r\n");
  if (first == std::string_view::npos) {
    return {};
  }
  size_t last = sv.find_last_not_of(" \t\r\n");
  return std::string(sv.substr(first, last - first + 1));
}

std::string EscapeQuotedString(std::string_view input) {
  std::string out;
  out.reserve(input.size() + 4);
  for (char c : input) {
    switch (c) {
    case '\\':
      out += "\\\\";
      break;
    case '"':
      out += "\\\"";
      break;
    case '\n':
      out += "\\n";
      break;
    case '\r':
      out += "\\r";
      break;
    case '\t':
      out += "\\t";
      break;
    default:
      out += c;
      break;
    }
  }
  return out;
}

std::string ParseStringValue(std::string_view raw) {
  std::string trimmed = Trim(raw);
  if (trimmed.size() >= 2 && trimmed.front() == '"' && trimmed.back() == '"') {
    std::string out;
    out.reserve(trimmed.size() - 2);
    for (size_t i = 1; i + 1 < trimmed.size(); ++i) {
      char c = trimmed[i];
      if (c == '\\' && i + 2 < trimmed.size()) {
        char next = trimmed[++i];
        switch (next) {
        case '\\': out += '\\'; break;
        case '"':  out += '"';  break;
        case 'n':  out += '\n'; break;
        case 'r':  out += '\r'; break;
        case 't':  out += '\t'; break;
        default:   out += next; break;
        }
      } else {
        out += c;
      }
    }
    return out;
  }
  return trimmed;
}

bool ParseBoolValue(std::string_view raw, bool &outValue) {
  std::string val = Trim(raw);
  std::transform(val.begin(), val.end(), val.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  if (val == "true" || val == "1" || val == "yes") {
    outValue = true;
    return true;
  }
  if (val == "false" || val == "0" || val == "no") {
    outValue = false;
    return true;
  }
  return false;
}

template <size_t N>
bool ParseBracketIntArray(std::string_view raw, std::array<int, N> &outValues) {
  std::string s = Trim(raw);
  if (s.size() < 2 || s.front() != '[' || s.back() != ']') {
    return false;
  }
  s = s.substr(1, s.size() - 2);
  std::stringstream ss(s);
  std::string token;
  size_t idx = 0;
  while (std::getline(ss, token, ',') && idx < N) {
    std::string trimmed = Trim(token);
    if (trimmed.empty()) {
      return false;
    }
    try {
      size_t pos = 0;
      int value = std::stoi(trimmed, &pos);
      if (pos != trimmed.size()) {
        return false;
      }
      outValues[idx++] = value;
    } catch (...) {
      return false;
    }
  }
  return idx == N && !std::getline(ss, token, ',');
}

template <size_t N>
bool ParseBracketFloatArray(std::string_view raw, std::array<float, N> &outValues) {
  std::string s = Trim(raw);
  if (s.size() < 2 || s.front() != '[' || s.back() != ']') {
    return false;
  }
  s = s.substr(1, s.size() - 2);
  std::stringstream ss(s);
  std::string token;
  size_t idx = 0;
  while (std::getline(ss, token, ',') && idx < N) {
    std::string trimmed = Trim(token);
    if (trimmed.empty()) {
      return false;
    }
    try {
      size_t pos = 0;
      float value = std::stof(trimmed, &pos);
      if (pos != trimmed.size()) {
        return false;
      }
      outValues[idx++] = value;
    } catch (...) {
      return false;
    }
  }
  return idx == N && !std::getline(ss, token, ',');
}

} // namespace

SpriteRegion *TextureMetadata::FindRegion(std::string_view name) {
  for (auto &region : Regions) {
    if (region.Name == name) {
      return &region;
    }
  }
  return nullptr;
}

const SpriteRegion *TextureMetadata::FindRegion(std::string_view name) const {
  for (const auto &region : Regions) {
    if (region.Name == name) {
      return &region;
    }
  }
  return nullptr;
}

void TextureMetadata::AddOrUpdateRegion(const SpriteRegion &region) {
  if (region.Name.empty()) {
    ELYSIUM_CORE_WARN("TextureMetadata::AddOrUpdateRegion: Ignoring region with empty name.");
    return;
  }

  if (SpriteRegion *existing = FindRegion(region.Name)) {
    *existing = region;
    return;
  }
  Regions.push_back(region);
}

bool TextureMetadata::RemoveRegion(std::string_view name) {
  auto it = std::remove_if(Regions.begin(), Regions.end(), [name](const SpriteRegion &r) {
    return r.Name == name;
  });
  if (it == Regions.end()) {
    return false;
  }
  Regions.erase(it, Regions.end());
  return true;
}

std::filesystem::path TextureMetadataSerializer::GetMetaPath(const std::filesystem::path &texturePath) {
  if (texturePath.empty()) {
    return {};
  }
  std::filesystem::path metaPath = texturePath;
  metaPath += ".elymeta";
  return metaPath;
}

bool TextureMetadataSerializer::Serialize(const TextureMetadata &metadata,
                                          const std::filesystem::path &metaFilePath) {
  if (metaFilePath.empty()) {
    ELYSIUM_CORE_ERROR("TextureMetadataSerializer::Serialize: Empty file path.");
    return false;
  }

  std::error_code ec;
  if (metaFilePath.has_parent_path()) {
    std::filesystem::create_directories(metaFilePath.parent_path(), ec);
  }

  std::ofstream out(metaFilePath);
  if (!out.is_open()) {
    ELYSIUM_CORE_ERROR("TextureMetadataSerializer: Failed to open '{}' for writing.",
                       metaFilePath.string());
    return false;
  }

  out << "# Elysium Engine Texture Metadata\n";
  out << "# Version: 1.0\n";
  out << "TextureHandle: " << static_cast<uint64_t>(metadata.TextureHandle) << "\n";
  out << "FilterSmooth: " << (metadata.FilterSmooth ? "true" : "false") << "\n";

  if (metadata.Regions.empty()) {
    out << "Regions: []\n";
  } else {
    out << "Regions:\n";
    out << std::setprecision(6);
    for (const auto &region : metadata.Regions) {
      out << "  - Name: \"" << EscapeQuotedString(region.Name) << "\"\n";
      out << "    Rect: [" << region.Rect.position.x << ", "
          << region.Rect.position.y << ", "
          << region.Rect.size.x << ", "
          << region.Rect.size.y << "]\n";
      out << "    Pivot: [" << region.Pivot.x << ", " << region.Pivot.y << "]\n";
      out << "    Border: [" << region.Border.x << ", "
          << region.Border.y << ", "
          << region.Border.z << ", "
          << region.Border.w << "]\n";
    }
  }

  if (!out.good()) {
    ELYSIUM_CORE_ERROR("TextureMetadataSerializer: Error while writing '{}'.",
                       metaFilePath.string());
    return false;
  }

  ELYSIUM_CORE_TRACE("TextureMetadataSerializer: Saved '{}' ({} regions)",
                     metaFilePath.string(), metadata.Regions.size());
  return true;
}

bool TextureMetadataSerializer::Deserialize(const std::filesystem::path &metaFilePath,
                                            TextureMetadata &outMetadata) {
  std::error_code ec;
  if (metaFilePath.empty() || !std::filesystem::exists(metaFilePath, ec)) {
    return false;
  }

  std::ifstream in(metaFilePath);
  if (!in.is_open()) {
    ELYSIUM_CORE_ERROR("TextureMetadataSerializer: Failed to open '{}' for reading.",
                       metaFilePath.string());
    return false;
  }

  outMetadata = TextureMetadata{};

  bool inRegions = false;
  bool hasCurrentRegion = false;
  SpriteRegion currentRegion;

  auto flushRegion = [&]() {
    if (hasCurrentRegion && !currentRegion.Name.empty()) {
      outMetadata.AddOrUpdateRegion(currentRegion);
    }
    currentRegion = SpriteRegion{};
    hasCurrentRegion = false;
  };

  auto applyRegionField = [&](std::string_view key, std::string_view val) {
    if (key == "Name") {
      currentRegion.Name = ParseStringValue(val);
    } else if (key == "Rect") {
      std::array<int, 4> rectVals{};
      if (ParseBracketIntArray<4>(val, rectVals)) {
        currentRegion.Rect = sf::IntRect({rectVals[0], rectVals[1]},
                                         {rectVals[2], rectVals[3]});
      }
    } else if (key == "Pivot") {
      std::array<float, 2> pivotVals{};
      if (ParseBracketFloatArray<2>(val, pivotVals)) {
        currentRegion.Pivot = sf::Vector2f(pivotVals[0], pivotVals[1]);
      }
    } else if (key == "Border") {
      std::array<int, 4> borderVals{};
      if (ParseBracketIntArray<4>(val, borderVals)) {
        currentRegion.Border = sf::Vector4i{borderVals[0], borderVals[1],
                                            borderVals[2], borderVals[3]};
      }
    }
  };

  std::string line;
  while (std::getline(in, line)) {
    std::string trimmed = Trim(line);
    if (trimmed.empty() || trimmed[0] == '#') {
      continue;
    }

    if (trimmed.rfind("TextureHandle:", 0) == 0) {
      inRegions = false;
      std::string val = Trim(std::string_view(trimmed).substr(14));
      if (!val.empty()) {
        try {
          outMetadata.TextureHandle = AssetHandle(std::stoull(val));
        } catch (...) {
          ELYSIUM_CORE_WARN("TextureMetadataSerializer: Invalid TextureHandle '{}' in '{}'",
                            val, metaFilePath.string());
        }
      }
    } else if (trimmed.rfind("FilterSmooth:", 0) == 0) {
      inRegions = false;
      bool smooth = false;
      if (ParseBoolValue(std::string_view(trimmed).substr(13), smooth)) {
        outMetadata.FilterSmooth = smooth;
      }
    } else if (trimmed.rfind("Regions:", 0) == 0) {
      flushRegion();
      std::string rest = Trim(std::string_view(trimmed).substr(8));
      inRegions = (rest != "[]");
    } else if (inRegions) {
      if (trimmed.rfind("-", 0) == 0) {
        flushRegion();
        hasCurrentRegion = true;
        std::string afterDash = Trim(std::string_view(trimmed).substr(1));
        if (!afterDash.empty()) {
          size_t colon = afterDash.find(':');
          if (colon != std::string::npos) {
            std::string key = Trim(std::string_view(afterDash).substr(0, colon));
            std::string val = Trim(std::string_view(afterDash).substr(colon + 1));
            applyRegionField(key, val);
          }
        }
      } else if (hasCurrentRegion) {
        size_t colon = trimmed.find(':');
        if (colon != std::string::npos) {
          std::string key = Trim(std::string_view(trimmed).substr(0, colon));
          std::string val = Trim(std::string_view(trimmed).substr(colon + 1));
          applyRegionField(key, val);
        }
      }
    }
  }

  flushRegion();
  return true;
}

bool TextureMetadataSerializer::SerializeForTexture(const TextureMetadata &metadata,
                                                    const std::filesystem::path &texturePath) {
  return Serialize(metadata, GetMetaPath(texturePath));
}

bool TextureMetadataSerializer::DeserializeForTexture(const std::filesystem::path &texturePath,
                                                      TextureMetadata &outMetadata) {
  return Deserialize(GetMetaPath(texturePath), outMetadata);
}

} // namespace Elysium
