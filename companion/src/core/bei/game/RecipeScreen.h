#pragma once
// BEI-06 recipe screen model (pure core; no game objects).
//
// Ported from MiracleForest/BarelyEnoughItems @ 410ecfdeb794dd1b7d7844c0e3ea256091b069c8,
// adapted to Praxis like the rest of core/bei. Owns the navigation state of the
// recipe page: current item, recipe/uses mode, category groups, favorites and a
// bounded back stack. The ImGui layer stays a thin renderer over this model.

#include "core/model/ItemKey.h"
#include "core/recipe/RecipeIndex.h"
#include "core/state/Bookmarks.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace bei::core {

class RecipeScreen {
public:
    /// One flattened display row of the current view.
    struct Row {
        bool        isHeader{};        ///< Category title row.
        std::size_t group{};           ///< Group rank (valid always).
        std::size_t recipe{};          ///< RecipeIndex position (valid when !isHeader).
    };

    /// Attach the index and its generation. A generation change invalidates the
    /// cached view, so callers re-query counts after every setIndex().
    void setIndex(RecipeIndex const* index, std::uint64_t generation);

    /// Open the recipe view for `item` (pushes the current view onto the back
    /// stack). Reopening the same item consecutively is a no-op.
    void open(ItemKey const& item, LookupMode mode);
    /// Replace the current view without pushing history (favorites restore etc.).
    void show(ItemKey const& item, LookupMode mode);
    /// Step back one view. Returns false when the back stack is empty.
    bool back();
    /// Return to the item list (closes the view and clears the back stack).
    void close();

    [[nodiscard]] bool          open_() const noexcept { return mCurrent.has_value(); }
    [[nodiscard]] ItemKey const& item() const noexcept { return mCurrent->first; }
    [[nodiscard]] LookupMode     mode() const noexcept { return mCurrent->second; }
    void                         setMode(LookupMode mode);

    /// Cached category groups of the current view (ordering per RecipeIndex).
    [[nodiscard]] std::vector<CategoryGroup> const& groups() const noexcept { return mGroups; }

    /// Flattened row count of the current view (headers + recipe rows).
    [[nodiscard]] std::size_t rowCount() const noexcept { return mRows.size(); }
    /// Bounded slice of flattened rows; out-of-range pages are empty.
    [[nodiscard]] std::vector<Row> page(std::size_t pageIndex, std::size_t pageSize) const;
    /// Single flattened row; out-of-range positions return a header sentinel.
    [[nodiscard]] Row row(std::size_t position) const;

    /// Bounded, newest-first visit history for the strip UI (dedup consecutive).
    [[nodiscard]] std::vector<ItemKey> const& history() const noexcept { return mHistory; }
    /// Newest-first favorites the user starred explicitly.
    [[nodiscard]] Bookmarks const& favorites() const noexcept { return mFavorites; }
    /// Mutable favorites access (restore from persisted JSON etc.).
    [[nodiscard]] Bookmarks&       favorites() noexcept { return mFavorites; }
    /// Toggle the star; returns true when `item` is starred after the call.
    bool toggleFavorite(ItemKey const& item);
    [[nodiscard]] bool isFavorite(ItemKey const& item) const;

    static constexpr std::size_t MAX_BACK    = 64;
    static constexpr std::size_t MAX_HISTORY = 32;

private:
    void rebuildRows();

    RecipeIndex const*                            mIndex{};
    std::uint64_t                                 mGeneration{};
    std::optional<std::pair<ItemKey, LookupMode>> mCurrent; // item + mode
    std::vector<std::pair<ItemKey, LookupMode>>   mBack;    // bounded, newest last
    std::vector<CategoryGroup>                    mGroups;
    std::vector<Row>                              mRows;
    std::vector<ItemKey>                          mHistory; // newest first, bounded
    Bookmarks                                     mFavorites; // starred items, newest first
};

} // namespace bei::core
