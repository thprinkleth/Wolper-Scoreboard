#include "ScoreboardDataStore.h"

#include <utility>

namespace Scoreboard {

    DataStore& DataStore::Get() {
        static DataStore instance;
        return instance;
    }

    void DataStore::UpdateFromGameThread(Snapshot snapshot) {
        current_.store(std::make_shared<const Snapshot>(std::move(snapshot)), std::memory_order_release);
    }

    std::shared_ptr<const Snapshot> DataStore::GetSnapshot() const {
        return current_.load(std::memory_order_acquire);
    }

} // namespace Scoreboard
