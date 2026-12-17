#include "data/cache/CacheSharingSlot.hpp"

#include "util/Assert.hpp"

#include <atomic>
#include <cstddef>
#include <memory>
#include <optional>
#include <utility>

namespace data::cache {

CacheSharingSlot::CacheSharingSlot(std::shared_ptr<std::atomic<std::size_t>> counter)
    : counter_{std::move(counter)}
{
}

std::optional<CacheSharingSlot>
CacheSharingSlot::tryAcquire(std::shared_ptr<std::atomic<std::size_t>> counter, std::size_t limit)
{
    ASSERT(counter != nullptr, "Cache sharing slot counter must not be null");

    // Increment only while below the limit, so the counter never exceeds it even for a moment
    auto taken = counter->load();
    do {
        if (taken >= limit)
            return std::nullopt;
    } while (not counter->compare_exchange_weak(taken, taken + 1));

    return CacheSharingSlot{std::move(counter)};
}

CacheSharingSlot::CacheSharingSlot(CacheSharingSlot&& other) noexcept
    : counter_{std::move(other.counter_)}
{
}

CacheSharingSlot&
CacheSharingSlot::operator=(CacheSharingSlot&& other) noexcept
{
    if (this != &other) {
        // Free the slot of this permit now, not when the moved-from other is destroyed
        CacheSharingSlot const freed{std::move(*this)};
        counter_ = std::move(other.counter_);
    }
    return *this;
}

CacheSharingSlot::~CacheSharingSlot()
{
    if (counter_ != nullptr)
        --(*counter_);
}

}  // namespace data::cache
