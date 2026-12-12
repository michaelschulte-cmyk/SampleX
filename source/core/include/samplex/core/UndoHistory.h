#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace samplex::core
{

/** Snapshot-based undo/redo for a copyable value type (e.g. CueCollection).

    Usage (message thread):
        history.commit (before, "Add cue");   // after changing `state`
        if (auto s = history.undo (state)) state = *s;

    Snapshots are simple and robust: every undo step restores exactly the previous state,
    including ids. Memory is bounded by maxSteps. */
template <typename State>
class UndoHistory
{
public:
    explicit UndoHistory (std::size_t maxSteps = 200) : limit (maxSteps) {}

    /** Records `previous` as the state before the action just performed. Clears redo. */
    void commit (State previous, std::string description)
    {
        undoStack.push_back ({ std::move (previous), std::move (description) });
        redoStack.clear();

        if (undoStack.size() > limit)
            undoStack.erase (undoStack.begin());
    }

    /** Returns the state to restore, given the current state (which goes to redo). */
    std::optional<State> undo (const State& current)
    {
        if (undoStack.empty())
            return std::nullopt;

        auto entry = std::move (undoStack.back());
        undoStack.pop_back();
        redoStack.push_back ({ current, entry.description });
        return std::move (entry.state);
    }

    std::optional<State> redo (const State& current)
    {
        if (redoStack.empty())
            return std::nullopt;

        auto entry = std::move (redoStack.back());
        redoStack.pop_back();
        undoStack.push_back ({ current, entry.description });
        return std::move (entry.state);
    }

    void clear() { undoStack.clear(); redoStack.clear(); }

    [[nodiscard]] bool canUndo() const noexcept { return ! undoStack.empty(); }
    [[nodiscard]] bool canRedo() const noexcept { return ! redoStack.empty(); }
    [[nodiscard]] std::string undoDescription() const { return undoStack.empty() ? std::string() : undoStack.back().description; }
    [[nodiscard]] std::string redoDescription() const { return redoStack.empty() ? std::string() : redoStack.back().description; }
    [[nodiscard]] std::size_t numUndoSteps() const noexcept { return undoStack.size(); }

private:
    struct Entry
    {
        State state;
        std::string description;
    };

    std::size_t limit;
    std::vector<Entry> undoStack, redoStack;
};

} // namespace samplex::core
