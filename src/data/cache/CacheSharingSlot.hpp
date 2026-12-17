#pragma once

#include <atomic>
#include <cstddef>
#include <memory>
#include <optional>

namespace data::cache {

/**
 * @brief A permit for one in-flight request for the ledger cache.
 *
 * Holding it occupies one of the limited slots counted by a shared counter; destroying it frees
 * the slot. The only way to get a permit is @ref tryAcquire, so taking and freeing a slot live in
 * this class. The slot is freed exactly once: a moved-from permit frees nothing.
 *
 * The permit shares ownership of the counter, so it can outlive whatever gave it out.
 */
class CacheSharingSlot {
    std::shared_ptr<std::atomic<std::size_t>> counter_;  // null when moved from

    explicit CacheSharingSlot(std::shared_ptr<std::atomic<std::size_t>> counter);

public:
    /**
     * @brief Take a slot if fewer than @p limit slots are taken.
     *
     * The counter is incremented only while it is below the limit, so it never exceeds the limit,
     * even for a moment and even when called from several threads at once.
     *
     * @note It is a programming error (checked with ASSERT) to pass a null @p counter.
     *
     * @param counter The number of taken slots; shared by all permits for the same slots
     * @param limit The number of slots
     * @return The permit that holds the slot until it is destroyed; nullopt if all slots are taken
     */
    [[nodiscard]] static std::optional<CacheSharingSlot>
    tryAcquire(std::shared_ptr<std::atomic<std::size_t>> counter, std::size_t limit);

    /**
     * @brief Take over the slot of another permit.
     *
     * @param other The permit to take the slot from; it frees nothing after the move
     */
    CacheSharingSlot(CacheSharingSlot&& other) noexcept;

    /**
     * @brief Free the slot of this permit and take over the slot of another one.
     *
     * @param other The permit to take the slot from; it frees nothing after the move
     * @return This permit
     */
    CacheSharingSlot&
    operator=(CacheSharingSlot&& other) noexcept;

    CacheSharingSlot(CacheSharingSlot const&) = delete;
    CacheSharingSlot&
    operator=(CacheSharingSlot const&) = delete;

    /**
     * @brief Free the slot unless this permit was moved from.
     */
    ~CacheSharingSlot();
};

}  // namespace data::cache
