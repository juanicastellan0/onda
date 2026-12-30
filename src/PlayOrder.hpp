#pragma once
#include <algorithm>
#include <random>
#include <vector>

namespace onda {
// Shuffle order as a trail of queue rows: "previous" retraces it, and every track plays once
// before any repeats. Rows added to the queue later simply count as not played yet.
class PlayOrder {
public:
    explicit PlayOrder(unsigned seed = std::random_device{}()) : random_(seed) {}
    void reset(int current) {
        trail_.clear();
        at_ = 0;
        if (current >= 0) trail_.push_back(current);
    }
    // The listener picked a row; whatever was ahead in the trail no longer applies.
    void jumped(int row) {
        if (!trail_.empty() && trail_[at_] == row) return;
        if (!trail_.empty()) trail_.resize(at_ + 1);
        trail_.push_back(row);
        at_ = trail_.size() - 1;
    }
    // -1 when every track has played and wrap is false.
    int next(int size, bool wrap) {
        if (size <= 0) return -1;
        if (at_ + 1 < trail_.size()) return trail_[++at_];
        auto rows = unplayed(size);
        if (rows.empty()) {
            if (!wrap) return -1;
            reset(trail_[at_]);
            rows = unplayed(size);
            if (rows.empty()) return trail_[at_];
        }
        const auto pick = std::uniform_int_distribution<std::size_t>(0, rows.size() - 1)(random_);
        trail_.push_back(rows[pick]);
        at_ = trail_.size() - 1;
        return trail_[at_];
    }
    int previous() { return at_ > 0 ? trail_[--at_] : -1; }
    void removed(int row) {
        std::vector<int> kept;
        std::size_t position = 0;
        for (std::size_t i = 0; i < trail_.size(); ++i) {
            if (trail_[i] != row) kept.push_back(trail_[i] > row ? trail_[i] - 1 : trail_[i]);
            if (i == at_) position = kept.empty() ? 0 : kept.size() - 1;
        }
        trail_ = std::move(kept);
        at_ = position;
    }
private:
    std::vector<int> trail_;
    std::size_t at_{};
    std::mt19937 random_;
    std::vector<int> unplayed(int size) const {
        std::vector<char> played(static_cast<std::size_t>(size));
        for (int row : trail_) if (row < size) played[static_cast<std::size_t>(row)] = 1;
        std::vector<int> rows;
        for (int row = 0; row < size; ++row) if (!played[static_cast<std::size_t>(row)]) rows.push_back(row);
        return rows;
    }
};
} // namespace onda
