#pragma once

#include <string_view>

namespace data::cache {

/**
 * @brief Read-only policy deciding whether this node can share its ledger cache with other nodes.
 *
 * Used by @ref CacheSharingHandler to authorize requests and to check whether the cache can be
 * served.
 *
 * @note Implementations must be thread safe: the methods can be called from any thread.
 */
class CacheSharingPolicyInterface {
public:
    virtual ~CacheSharingPolicyInterface() = default;

    /**
     * @brief Whether this node can share its ledger cache right now.
     *
     * @return true if this node can share its ledger cache, false otherwise
     */
    [[nodiscard]] virtual bool
    canShare() const = 0;

    /**
     * @brief Check a token presented by another node against this node's token.
     *
     * @param token The token to check
     * @return true if @p token is valid, false otherwise
     */
    [[nodiscard]] virtual bool
    isTokenValid(std::string_view token) const = 0;
};

}  // namespace data::cache
