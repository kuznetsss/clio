#include "data/cache/CacheSharingHandler.hpp"

#include "data/cache/CacheSharingPolicyInterface.hpp"
#include "data/cache/LedgerCacheInterface.hpp"
#include "data/cache/impl/NetworkMessage.hpp"
#include "util/Assert.hpp"

#include <xrpl/basics/base_uint.h>

#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace data::cache {

CacheSharingHandler::CacheSharingHandler(
    std::shared_ptr<CacheSharingPolicyInterface const> policy,
    std::reference_wrapper<LedgerCacheInterface const> cache
)
    : policy_(std::move(policy)), cache_(cache)
{
    ASSERT(policy_ != nullptr, "Cache sharing policy must not be null");
}

std::expected<void, CacheSharingHandler::Error>
CacheSharingHandler::authorize(std::string_view token) const
{
    if (not policy_->isTokenValid(token))
        return std::unexpected{Error::BadToken};
    return {};
}

std::expected<std::string, CacheSharingHandler::Error>
CacheSharingHandler::makeChunk(std::optional<xrpl::uint256> const& after) const
{
    if (not policy_->canShare())
        return std::unexpected{Error::Unavailable};

    auto const chunk = cache_.get().getChunk(after);
    if (not chunk.has_value())
        return std::unexpected{Error::Unavailable};

    auto const continuation = chunk->entries.size() == LedgerCacheInterface::kChunkSize
        ? impl::Continuation::More
        : impl::Continuation::Last;

    return impl::NetworkMessage::serialize(chunk->latestSeq, chunk->entries, continuation);
}

}  // namespace data::cache
