#include "runtime/ShapeWorldStore.h"
#include "ll/api/reflection/Deserialization.h"
#include "ll/api/reflection/Serialization.h"
#include <nlohmann/json.hpp>
#include <Windows.h>
#include <fstream>
#include <string>

namespace praxis::companion {
namespace {
using Json = nlohmann::ordered_json;
constexpr std::size_t maxStoreBytes = 1024 * 1024;

// New overlay fields were added after the first world-scope store existed.
// Fill missing nested keys from the current defaults before the strict typed
// decode, exactly like the main config codec does, so an older per-world
// bucket keeps its shapes and gains safe defaults instead of being dropped.
void fillMissing(Json& target, Json const& defaults) {
    if (!target.is_object() || !defaults.is_object()) return;
    for (auto const& [key, value] : defaults.items()) {
        auto it = target.find(key);
        if (it == target.end()) {
            target[key] = value;
        } else if (it->is_object() && value.is_object()) {
            fillMissing(*it, value);
        }
    }
}

bool atomicWrite(std::filesystem::path const& path, std::string const& content) noexcept {    try {
        std::filesystem::create_directories(path.parent_path());
        auto temporary = path;
        temporary += ".pending-" + std::to_string(GetCurrentProcessId()) + "-"
            + std::to_string(GetTickCount64());
        {
            std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
            if (!output) return false;
            output.write(content.data(), static_cast<std::streamsize>(content.size()));
            output.close();
            if (!output) {
                std::error_code ignored;
                std::filesystem::remove(temporary, ignored);
                return false;
            }
        }
        if (!MoveFileExW(temporary.c_str(), path.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return false;
        }
        return true;
    } catch (...) {
        return false;
    }
}
} // namespace

bool loadShapeWorldStore(std::filesystem::path const& path, ShapeWorldRegistry& registry) noexcept {
    try {
        if (path.empty() || !std::filesystem::exists(path)) return true;
        std::error_code sizeError;
        auto const size = std::filesystem::file_size(path, sizeError);
        if (sizeError || size > maxStoreBytes) return false;
        std::ifstream input(path, std::ios::binary);
        if (!input) return false;
        std::string content((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        if (content.empty()) return true;
        auto document = Json::parse(content, nullptr, true, true);
        if (!document.is_object() || !document.contains("buckets")
            || !document["buckets"].is_array()) return false;
        registry.clear();
        for (auto const& entry : document["buckets"]) {
            if (registry.size() >= maxShapeWorldBuckets) break;
            if (!entry.is_object() || !entry.contains("key") || !entry["key"].is_string()
                || !entry.contains("options") || !entry["options"].is_object()) continue;
            auto optionsJson = entry["options"];
            auto const defaults = ll::reflection::serialize<Json>(ShapeOverlayOptions{});
            if (defaults) {
                fillMissing(optionsJson, *defaults);
                // Dynamic shape arrays need the same per-element defaults that
                // the main config codec applies to older fixed arrays.
                auto const& templateShapes = (*defaults)["shapes"];
                if (templateShapes.is_array() && !templateShapes.empty()
                    && optionsJson.contains("shapes") && optionsJson["shapes"].is_array()) {
                    for (auto& shape : optionsJson["shapes"])
                        if (shape.is_object()) fillMissing(shape, templateShapes[0]);
                }
            }
            ShapeOverlayOptions options;
            auto decoded = ll::reflection::deserialize(options, optionsJson);
            if (!decoded || !validShapeOverlayOptions(options)) continue;
            std::string label = entry.value("label", std::string{});
            int dimension = entry.value("dimension", 0);
            registry.put(entry["key"].get<std::string>(), std::move(label), dimension, options);
        }
        return true;
    } catch (...) {
        return false;
    }
}

bool saveShapeWorldStore(std::filesystem::path const& path, ShapeWorldRegistry const& registry) noexcept {
    try {
        if (path.empty()) return false;
        Json document = Json::object();
        document["version"] = 1;
        document["buckets"] = Json::array();
        for (auto const& bucket : registry.buckets()) {
            auto options = ll::reflection::serialize<Json>(bucket.options);
            if (!options) continue;
            Json entry = Json::object();
            entry["key"] = bucket.key;
            entry["label"] = bucket.label;
            entry["dimension"] = bucket.dimension;
            entry["options"] = std::move(*options);
            document["buckets"].push_back(std::move(entry));
        }
        auto content = document.dump(2);
        if (content.size() > maxStoreBytes) return false;
        return atomicWrite(path, content);
    } catch (...) {
        return false;
    }
}
} // namespace praxis::companion
