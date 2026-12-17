#pragma once

#include "data/cache/CacheSharingSlot.hpp"

#include <xrpl/basics/base_uint.h>

#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace data::cache {

/**
 * @brief Interface of the transport-agnostic logic of serving the ledger cache to other nodes.
 *
 * A web handler serves one request for a chunk of the cache in this sequence:
 * 1. Call @ref authorize with the token from the request before posting any work. It is cheap and
 *    rejects unauthorized requests early.
 * 2. Once the request is accepted, call @ref tryAcquireSlot and keep the slot until the job of
 *    step 3 ends, including while it waits in the work queue. If the work queue rejects the job,
 *    the slot must be freed too.
 * 3. Post a job to the work queue that calls @ref makeChunk with the slot and the key from the
 *    request. @ref makeChunk requires the slot, so taking one can't be forgotten.
 *
 * Errors are reported as @ref Error; the web handlers map them to their responses.
 *
 * @note Implementations must be thread safe: the methods can be called from any thread.
 */
class CacheSharingHandlerInterface {
public:
    /**
     * @brief Why a request for the cache can't be served.
     */
    enum class Error {
        BadToken,     ///< The token presented by the requesting node is not valid
        Unavailable,  ///< This node can't share its cache at the moment
        Busy,         ///< Too many requests for the cache are in flight
    };

    virtual ~CacheSharingHandlerInterface() = default;

    /**
     * @brief Check the token presented by the requesting node.
     *
     * Only the token is checked; whether this node shares its cache is checked by @ref makeChunk.
     *
     * @param token The token from the request
     * @return Nothing on success; Error::BadToken if the token is not valid
     */
    [[nodiscard]] virtual std::expected<void, Error>
    authorize(std::string_view token) const = 0;

    /**
     * @brief Take one of the limited slots for in-flight requests for the cache.
     *
     * The number of requests in flight at the same time is limited for all requesting nodes
     * together.
     *
     * @return The permit that holds the slot until it is destroyed; Error::Busy if all slots are
     * taken
     */
    [[nodiscard]] virtual std::expected<CacheSharingSlot, Error>
    tryAcquireSlot() const = 0;

    /**
     * @brief Copy a chunk of the cache out and encode it as a network message.
     *
     * @param slot The slot taken for this request with @ref tryAcquireSlot; it proves that a slot
     * is held and is not consumed. The caller must keep it alive until the job that calls this ends
     * @param after The key to start after; nullopt to start from the beginning of the cache
     * @return The encoded network message; Error::Unavailable if this node can't share its cache
     * or the cache can't be served
     */
    [[nodiscard]] virtual std::expected<std::string, Error>
    makeChunk(CacheSharingSlot const& slot, std::optional<xrpl::uint256> const& after) const = 0;
};

}  // namespace data::cache
