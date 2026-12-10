#pragma once
// Per-world / per-dimension MiniHUD shape scoping.
//
// MiniHUD itself stores its shapes in one global config. The user explicitly
// requested world/dimension isolation, so Praxis keeps a small bounded registry
// keyed by the level identity plus the dimension id. The registry is deliberately
// pure (no file or game access) so lifecycle behaviour can be regression-tested:
//   * a key is the canonical (level id | dimension) string,
//   * buckets never leak into each other,
//   * overwriting one bucket leaves all others untouched,
//   * the registry refuses invalid keys/options and is capacity-bounded.
// The runtime layer serialises this registry next to the profile.
#include "core/ShapeOverlayGeometry.h"
#include <algorithm>
#include <cctype>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace praxis::companion {

inline constexpr std::size_t maxShapeWorldBuckets = 64;
inline constexpr std::size_t maxShapeWorldKeyLength = 160;

inline std::string sanitizeShapeWorldIdentity(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (unsigned char c : value) {
        if (c < 32 || c == 127 || c == '|' || c == '\\' || c == '/' || c == ':' || c == '*'
            || c == '?' || c == '"' || c == '<' || c == '>' || c == '#')
            result.push_back('_');
        else
            result.push_back(static_cast<char>(c));
    }
    while (!result.empty() && (result.back() == ' ' || result.back() == '.')) result.pop_back();
    while (!result.empty() && result.front() == ' ') result.erase(result.begin());
    return result;
}

// Empty when neither the level id nor the level name is available. The caller
// must then keep using the global shape list rather than inventing a bucket.
inline std::string makeShapeWorldKey(std::string_view levelId, std::string_view levelName,
                                     int dimension) {
    std::string identity = sanitizeShapeWorldIdentity(levelId);
    if (identity.empty()) identity = sanitizeShapeWorldIdentity(levelName);
    if (identity.empty()) return {};
    std::string key = std::move(identity);
    key += '|';
    key += std::to_string(dimension);
    if (key.size() > maxShapeWorldKeyLength) return {};
    return key;
}

inline std::string shapeDimensionName(int dimension) {
    switch (dimension) {
    case 0: return "オーバーワールド";
    case 1: return "ネザー";
    case 2: return "エンド";
    default: return "ディメンション " + std::to_string(dimension);
    }
}

inline std::string makeShapeWorldLabel(std::string_view levelName, int dimension) {
    std::string label = sanitizeShapeWorldIdentity(levelName);
    if (label.empty()) label = "ワールド";
    label += " / ";
    label += shapeDimensionName(dimension);
    if (label.size() > 128) label.resize(128);
    return label;
}

inline bool validShapeWorldKey(std::string_view key) noexcept {
    if (key.empty() || key.size() > maxShapeWorldKeyLength) return false;
    for (unsigned char c : key) {
        if (c < 32 || c == 127) return false;
    }
    return key.find('|') != std::string_view::npos;
}

struct ShapeWorldBucket {
    std::string key{};
    std::string label{};
    int dimension{};
    ShapeOverlayOptions options{};
    bool operator==(ShapeWorldBucket const&) const = default;
};

class ShapeWorldRegistry {
public:
    std::optional<ShapeOverlayOptions> find(std::string_view key) const {
        auto const it = std::find_if(buckets_.begin(), buckets_.end(),
            [&](ShapeWorldBucket const& bucket) { return bucket.key == key; });
        if (it == buckets_.end()) return std::nullopt;
        return it->options;
    }

    ShapeWorldBucket const* findBucket(std::string_view key) const {
        auto const it = std::find_if(buckets_.begin(), buckets_.end(),
            [&](ShapeWorldBucket const& bucket) { return bucket.key == key; });
        return it == buckets_.end() ? nullptr : &*it;
    }

    // Overwrites an existing key or appends. A new key is refused when the
    // registry is full, or when the key/options are not representable.
    bool put(std::string key, std::string label, int dimension,
             ShapeOverlayOptions const& options) {
        if (!validShapeWorldKey(key) || !validShapeOverlayOptions(options)) return false;
        if (label.size() > 128) label.resize(128);
        auto const it = std::find_if(buckets_.begin(), buckets_.end(),
            [&](ShapeWorldBucket const& bucket) { return bucket.key == key; });
        if (it != buckets_.end()) {
            it->label = std::move(label);
            it->dimension = dimension;
            it->options = options;
            return true;
        }
        if (buckets_.size() >= maxShapeWorldBuckets) return false;
        buckets_.push_back({std::move(key), std::move(label), dimension, options});
        return true;
    }

    bool erase(std::string_view key) {
        return std::erase_if(buckets_, [&](ShapeWorldBucket const& bucket) {
            return bucket.key == key;
        }) != 0;
    }

    void clear() { buckets_.clear(); }
    std::size_t size() const { return buckets_.size(); }
    std::vector<ShapeWorldBucket> const& buckets() const { return buckets_; }

private:
    std::vector<ShapeWorldBucket> buckets_{};
};

} // namespace praxis::companion
