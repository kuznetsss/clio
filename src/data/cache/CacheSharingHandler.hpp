#pragma once

#include "data/cache/CacheSharingHandlerInterface.hpp"
#include "data/cache/CacheSharingPolicyInterface.hpp"
#include "data/cache/CacheSharingSlot.hpp"
#include "data/cache/LedgerCacheInterface.hpp"

#include <xrpl/basics/base_uint.h>

#include <atomic>
#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace data::cache {

/**
 * @brief Transport-agnostic logic of serving the ledger cache to other nodes.
 *
 * A web handler serves one request for a chunk of the cache in this sequence:
 * 1. Call @ref authorize with the token from the request before posting any work. It is cheap and
 *    rejects unauthorized requests early.
 * 2. Once the request is accepted, call @ref tryAcquireSlot and keep the slot until the job of
 *    step 3 ends, including while it waits in the work queue. If the work queue rejects the job,
 *    the slot must be freed too.
 * 3. Post a job to the work queue that calls @ref makeChunk with the slot and the key from the
 *    request; the job copies up to @ref LedgerCacheInterface::kChunkSize entries out of the cache
 *    and encodes them as a network message (see impl::NetworkMessage). @ref makeChunk requires
 *    the slot, so taking one can't be forgotten.
 *
 * Errors are reported as @ref Error; the web handlers map them to their responses (BadToken to
 * Unauthorized, Unavailable and Busy to Service Unavailable).
 *
 * @note Thread safe: the methods are const, the policy and the cache are thread safe and the
 * number of taken slots is atomic.
 */
class CacheSharingHandler : public CacheSharingHandlerInterface {
    std::shared_ptr<CacheSharingPolicyInterface const> policy_;
    std::reference_wrapper<LedgerCacheInterface const> cache_;
    std::size_t maxConcurrentRequests_;
    // Number of taken slots; shared with the permits, so a permit can outlive the handler
    std::shared_ptr<std::atomic<std::size_t>> takenSlots_ =
        std::make_shared<std::atomic<std::size_t>>(0);

public:
    /**
     * @brief Construct a CacheSharingHandler.
     *
     * @note It is a programming error (checked with ASSERT) to pass a null @p policy or a zero
     * @p maxConcurrentRequests.
     *
     * @param policy Decides whether the cache can be shared and checks tokens
     * @param cache The ledger cache to serve
     * @param maxConcurrentRequests The number of slots, i.e. how many requests for the cache can be
     * in flight at the same time
     */
    CacheSharingHandler(
        std::shared_ptr<CacheSharingPolicyInterface const> policy,
        std::reference_wrapper<LedgerCacheInterface const> cache,
        std::size_t maxConcurrentRequests
    );

    /**
     * @brief Check the token presented by the requesting node.
     *
     * Only the token is checked; whether this node shares its cache is checked by @ref makeChunk.
     *
     * @param token The token from the request
     * @return Nothing on success; Error::BadToken if the token is not valid
     */
    [[nodiscard]] std::expected<void, Error>
    authorize(std::string_view token) const override;

    /**
     * @brief Take one of the limited slots for in-flight requests for the cache.
     *
     * The slots are shared by all requesting nodes, including whitelisted ones. The number of
     * taken slots never exceeds the limit, even when called from several threads at once.
     *
     * @return The permit that holds the slot until it is destroyed; Error::Busy if all slots are
     * taken
     */
    [[nodiscard]] std::expected<CacheSharingSlot, Error>
    tryAcquireSlot() const override;

    /**
     * @brief Copy a chunk of the cache out and encode it as a network message.
     *
     * The chunk holds up to @ref LedgerCacheInterface::kChunkSize entries with keys strictly
     * greater than @p after. The message has Continuation::More if the chunk is full and
     * Continuation::Last otherwise. If exactly kChunkSize entries remain, the next request gets an
     * empty message with Continuation::Last.
     *
     * @param slot The slot taken for this request with @ref tryAcquireSlot; only proves that a slot
     * is held. The caller keeps it until the job that calls this ends
     * @param after The key to start after; nullopt to start from the beginning of the cache
     * @return The encoded network message; Error::Unavailable if this node can't share its cache
     * or the cache can't be served
     */
    [[nodiscard]] std::expected<std::string, Error>
    makeChunk(
        CacheSharingSlot const& slot,
        std::optional<xrpl::uint256> const& after
    ) const override;
};

}  // namespace data::cache
