#pragma once

#include "data/cache/CacheSharingPolicyInterface.hpp"
#include "data/cache/LedgerCacheInterface.hpp"

#include <xrpl/basics/base_uint.h>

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
 * 2. Post a job to the work queue that calls @ref makeChunk with the key from the request; the
 *    job copies up to @ref LedgerCacheInterface::kChunkSize entries out of the cache and encodes
 *    them as a network message (see impl::NetworkMessage).
 *
 * Errors are reported as @ref Error; the web handlers map them to their responses (BadToken to
 * Unauthorized, Unavailable to Service Unavailable).
 *
 * @note Thread safe: the methods are const and both the policy and the cache are thread safe.
 */
class CacheSharingHandler {
public:
    /**
     * @brief Why a request for the cache can't be served.
     */
    enum class Error {
        BadToken,     ///< The token presented by the requesting node is not valid
        Unavailable,  ///< This node can't share its cache at the moment
    };

private:
    std::shared_ptr<CacheSharingPolicyInterface const> policy_;
    std::reference_wrapper<LedgerCacheInterface const> cache_;

public:
    /**
     * @brief Construct a CacheSharingHandler.
     *
     * @note It is a programming error (checked with ASSERT) to pass a null @p policy.
     *
     * @param policy Decides whether the cache can be shared and checks tokens
     * @param cache The ledger cache to serve
     */
    CacheSharingHandler(
        std::shared_ptr<CacheSharingPolicyInterface const> policy,
        std::reference_wrapper<LedgerCacheInterface const> cache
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
    authorize(std::string_view token) const;

    /**
     * @brief Copy a chunk of the cache out and encode it as a network message.
     *
     * The chunk holds up to @ref LedgerCacheInterface::kChunkSize entries with keys strictly
     * greater than @p after. The message has Continuation::More if the chunk is full and
     * Continuation::Last otherwise. If exactly kChunkSize entries remain, the next request gets an
     * empty message with Continuation::Last.
     *
     * @param after The key to start after; nullopt to start from the beginning of the cache
     * @return The encoded network message; Error::Unavailable if this node can't share its cache
     * or the cache can't be served
     */
    [[nodiscard]] std::expected<std::string, Error>
    makeChunk(std::optional<xrpl::uint256> const& after) const;
};

}  // namespace data::cache
