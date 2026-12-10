#pragma once
// UTF-8-safe text fitting shared by the Jade policy and renderer.
//
// The Jade panel is measured with the same font that draws it (the shared
// ImGui Japanese font) and the text column is the measured width. This helper
// is therefore only responsible for two things:
//   1. never split a multi-byte code point, and
//   2. when a genuinely long line cannot fit the (viewport-capped) column,
//      make the truncation visible with a UTF-8 ellipsis instead of silently
//      dropping the final glyph.
#include <cstddef>
#include <string>
#include <string_view>

namespace praxis::companion {

// Largest UTF-8 code-point boundary at or before `bytes`. `text` need not be
// valid UTF-8; stray continuation bytes simply keep the boundary moving left.
inline std::size_t utf8PrefixBytes(std::string_view text, std::size_t bytes) noexcept {
    if (bytes >= text.size()) return text.size();
    while (bytes > 0 && (static_cast<unsigned char>(text[bytes]) & 0xc0) == 0x80) --bytes;
    return bytes;
}

// Start of the previous code point when walking back from `bytes`. `bytes` is
// expected to be a boundary; the loop always makes progress so malformed input
// cannot trap a fit loop.
inline std::size_t utf8PreviousBytes(std::string_view text, std::size_t bytes) noexcept {
    if (bytes == 0) return 0;
    if (bytes > text.size()) bytes = text.size();
    --bytes;
    while (bytes > 0 && (static_cast<unsigned char>(text[bytes]) & 0xc0) == 0x80) --bytes;
    return bytes;
}

inline constexpr std::string_view utf8Ellipsis = "\xe2\x80\xa6";

// Fit `text` into `maxWidth` using the caller's measured-width function (the
// same metric the renderer uses). The result is either the original text, or a
// prefix followed by a visible ellipsis. A sub-pixel tolerance keeps an exact
// column from shaving the last glyph on a floating-point round trip.
template <class MeasureWidth>
std::string fitUtf8Text(std::string_view text, std::size_t maxBytes, float maxWidth,
                        MeasureWidth&& measuredWidth) {
    std::size_t const limit = utf8PrefixBytes(text, maxBytes);
    std::string_view const bounded = text.substr(0, limit);
    if (bounded.empty() || !(maxWidth > 0.0f)) return {};
    float const tolerance = 0.25f;
    if (measuredWidth(bounded) <= maxWidth + tolerance) return std::string(bounded);

    std::size_t cut = limit;
    while (cut > 0) {
        cut = utf8PreviousBytes(bounded, cut);
        std::string candidate(bounded.substr(0, cut));
        candidate += utf8Ellipsis;
        if (measuredWidth(candidate) <= maxWidth + tolerance) return candidate;
    }
    // Even the ellipsis alone overflows a tiny column: no fake glyph.
    return {};
}

} // namespace praxis::companion
