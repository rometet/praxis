// BEI-06 recipe screen model implementation.
// Ported from MiracleForest/BarelyEnoughItems @ 410ecfdeb794dd1b7d7844c0e3ea256091b069c8
// (LGPL-3.0-or-later); license bundle in licenses/BarelyEnoughItems/. Pure core:
// host-tested by BeiCoreTests, rendered by the ImGui layer in gui/GuiBridge.cpp.
#include "game/RecipeScreen.h"

#include <algorithm>
#include <utility>

namespace bei::core {

void RecipeScreen::setIndex(RecipeIndex const* index, std::uint64_t generation) {
    if (mIndex == index && mGeneration == generation) return;
    mIndex      = index;
    mGeneration = generation;
    mGroups.clear();
    mRows.clear();
}

void RecipeScreen::open(ItemKey const& item, LookupMode mode) {
    if (mCurrent && *mCurrent == std::pair(item, mode)) return; // consecutive reopen: no-op
    if (mCurrent) {
        mBack.push_back(*mCurrent);
        if (mBack.size() > MAX_BACK) mBack.erase(mBack.begin()); // bounded: drop the oldest
    }
    show(item, mode);
}

void RecipeScreen::show(ItemKey const& item, LookupMode mode) {
    mCurrent = std::pair(item, mode);
    if (mHistory.empty() || mHistory.front() != item) { // dedup consecutive visits
        mHistory.insert(mHistory.begin(), item);
        if (mHistory.size() > MAX_HISTORY) mHistory.pop_back(); // bounded: drop the oldest
    }
    rebuildRows();
}

bool RecipeScreen::back() {
    if (mBack.empty() || !mIndex) return false;
    auto previous = mBack.back();
    mBack.pop_back();
    show(previous.first, previous.second);
    return true;
}

void RecipeScreen::close() {
    mCurrent.reset();
    mBack.clear();
    mGroups.clear();
    mRows.clear();
}

void RecipeScreen::setMode(LookupMode mode) {
    if (!mCurrent || mCurrent->second == mode) return;
    mCurrent->second = mode;
    rebuildRows();
}

std::vector<RecipeScreen::Row> RecipeScreen::page(std::size_t pageIndex, std::size_t pageSize) const {
    std::vector<Row> rows;
    if (pageSize == 0) return rows;
    std::size_t const begin = pageIndex * pageSize;
    if (begin >= mRows.size()) return rows; // past-the-end page: empty (bounded scroll)
    std::size_t const end = std::min(begin + pageSize, mRows.size());
    rows.assign(mRows.begin() + static_cast<std::ptrdiff_t>(begin),
                mRows.begin() + static_cast<std::ptrdiff_t>(end));
    return rows;
}

RecipeScreen::Row RecipeScreen::row(std::size_t position) const {
    if (position >= mRows.size()) return Row{}; // header sentinel for out-of-range
    return mRows[position];
}

bool RecipeScreen::toggleFavorite(ItemKey const& item) {
    mFavorites.toggle(item);
    return mFavorites.contains(item);
}

bool RecipeScreen::isFavorite(ItemKey const& item) const { return mFavorites.contains(item); }

void RecipeScreen::rebuildRows() {
    mGroups.clear();
    mRows.clear();
    if (!mIndex || !mCurrent) return;
    mGroups = mIndex->lookup(mCurrent->first, mCurrent->second);
    for (std::size_t group = 0; group < mGroups.size(); ++group) {
        mRows.push_back(Row{true, group, 0});
        for (std::size_t recipe : mGroups[group].recipes) mRows.push_back(Row{false, group, recipe});
    }
}

} // namespace bei::core
