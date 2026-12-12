#include <catch2/catch_test_macros.hpp>

#include "samplex/core/Cue.h"
#include "samplex/core/UndoHistory.h"

using namespace samplex::core;

namespace { constexpr AssetId asset { 1 }; constexpr SamplePosition len = 100'000; }

TEST_CASE ("undo and redo restore exact cue states", "[undo]")
{
    CueCollection cues;
    UndoHistory<CueCollection> history;

    auto before = cues;
    const auto a = cues.addCue (asset, 0, 1000, len);
    history.commit (before, "Add cue");

    before = cues;
    cues.setRange (*a, 0, 500, len);
    history.commit (before, "Change cue end");

    const auto afterEdit = cues;
    CHECK (history.undoDescription() == "Change cue end");

    auto s = history.undo (cues);
    REQUIRE (s);
    cues = *s;
    CHECK (cues.find (*a)->range == SourceRange { 0, 1000 });

    s = history.undo (cues);
    REQUIRE (s);
    cues = *s;
    CHECK (cues.size() == 0);
    CHECK_FALSE (history.canUndo());

    s = history.redo (cues);
    cues = *s;
    s = history.redo (cues);
    cues = *s;
    CHECK (cues == afterEdit);
    CHECK_FALSE (history.canRedo());
}

TEST_CASE ("a new action clears redo, history is bounded", "[undo]")
{
    CueCollection cues;
    UndoHistory<CueCollection> history (3);

    for (int i = 0; i < 5; ++i)
    {
        auto before = cues;
        cues.addCue (asset, 0, 10 + i, len);
        history.commit (before, "Add");
    }
    CHECK (history.numUndoSteps() == 3);

    cues = *history.undo (cues);
    CHECK (history.canRedo());
    auto before = cues;
    cues.addCue (asset, 0, 99, len);
    history.commit (before, "Add");
    CHECK_FALSE (history.canRedo());
}

TEST_CASE ("undo also restores the id counter consistently", "[undo]")
{
    CueCollection cues;
    UndoHistory<CueCollection> history;
    auto before = cues;
    const auto a = cues.addCue (asset, 0, 10, len);
    history.commit (before, "Add");
    cues = *history.undo (cues);
    // The snapshot restores the counter too. A new cue may get the undone id again; that is
    // safe because every reference to the undone cue lives in the same snapshot.
    const auto b = cues.addCue (asset, 0, 10, len);
    REQUIRE ((a && b));
    CHECK (cues.size() == 1);
}
