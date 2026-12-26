#pragma once

#include <cstddef>
#include <utility>
#include <vector>

namespace engine {

// Undo and redo by keeping whole copies of a document.
template <typename T>
class History {
public:
    explicit History(T initial, std::size_t limit = 200) : limit_(limit) { states_.push_back(std::move(initial)); }

    // Call when no edit is in progress. Records the document if it changed since the last call.
    void track(const T& document) {
        if (document == states_[current_]) {
            return;
        }
        states_.resize(current_ + 1); // A new edit discards everything that was undone.
        states_.push_back(document);
        if (states_.size() > limit_) {
            states_.erase(states_.begin());
        }
        current_ = states_.size() - 1;
    }

    bool canUndo() const { return current_ > 0; }
    bool canRedo() const { return current_ + 1 < states_.size(); }
    // Both return the state to continue from; without one to go to, that is the current state.
    const T& undo() { return states_[canUndo() ? --current_ : current_]; }
    const T& redo() { return states_[canRedo() ? ++current_ : current_]; }

private:
    std::vector<T> states_;
    std::size_t current_ = 0;
    std::size_t limit_;
};

} // namespace engine
