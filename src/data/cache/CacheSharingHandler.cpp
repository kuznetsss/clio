#include "data/cache/CacheSharingHandler.hpp"

#include "data/cache/CacheSharingPolicyInterface.hpp"
#include "data/cache/CacheSharingSlot.hpp"
#include "data/cache/LedgerCacheInterface.hpp"
#include "data/cache/impl/NetworkMessage.hpp"
#include "util/Assert.hpp"

#include <xrpl/basics/base_uint.h>

#include <cstddef>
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
    std::reference_wrapper<LedgerCacheInterface const> cache,
    std::size_t maxConcurrentRequests
)
    : policy_(std::move(policy)), cache_(cache), maxConcurrentRequests_(maxConcurrentRequests)
{
    ASSERT(policy_ != nullptr, "Cache sharing policy must not be null");
    ASSERT(maxConcurrentRequests_ > 0, "Max concurrent cache sharing requests must be positive");
}

std::expected<void, CacheSharingHandler::Error>
CacheSharingHandler::authorize(std::string_view token) const
{
    if (not policy_->isTokenValid(token))
        return std::unexpected{Error::BadToken};
    return {};
}

std::expected<CacheSharingSlot, CacheSharingHandler::Error>
CacheSharingHandler::tryAcquireSlot() const
{
    auto slot = CacheSharingSlot::tryAcquire(takenSlots_, maxConcurrentRequests_);
    if (not slot.has_value())
        return std::unexpected{Error::Busy};
    return *std::move(slot);
}

std::expected<std::string, CacheSharingHandler::Error>
CacheSharingHandler::makeChunk(
    [[maybe_unused]] CacheSharingSlot const& slot,
    std::optional<xrpl::uint256> const& after
) const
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
