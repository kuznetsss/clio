#include "cluster/ClusterCommunicationService.hpp"

#include "cluster/CacheDonors.hpp"
#include "cluster/CacheSharingState.hpp"
#include "data/BackendInterface.hpp"
#include "data/cache/LedgerCacheLoadingState.hpp"
#include "etl/SystemState.hpp"
#include "etl/WriterState.hpp"
#include "util/config/ConfigDefinition.hpp"

#include <chrono>
#include <expected>
#include <memory>
#include <string>
#include <utility>

namespace cluster {

ClusterCommunicationService::ClusterCommunicationService(
    std::shared_ptr<data::BackendInterface> backend,
    std::unique_ptr<etl::WriterStateInterface> writerState,
    std::unique_ptr<data::cache::LedgerCacheLoadingStateInterface> cacheLoadingState,
    std::shared_ptr<CacheSharingState const> cacheSharingState,
    std::shared_ptr<CacheDonors> cacheDonors,
    std::chrono::steady_clock::duration readInterval,
    std::chrono::steady_clock::duration writeInterval
)
    : backend_(
          ctx_,
          std::move(backend),
          writerState->clone(),
          cacheLoadingState->clone(),
          std::move(cacheSharingState),
          readInterval,
          writeInterval
      )
    , writerDecider_(ctx_, std::move(writerState))
    , cacheLoaderDecider_(ctx_, std::move(cacheLoadingState))
    , cacheDonors_(std::move(cacheDonors))
{
}

void
ClusterCommunicationService::run()
{
    backend_.subscribeToNewState([this](auto&&... args) {
        metrics_.onNewState(std::forward<decltype(args)>(args)...);
    });
    backend_.subscribeToNewState([this](auto&&... args) {
        writerDecider_.onNewState(std::forward<decltype(args)>(args)...);
    });
    backend_.subscribeToNewState([this](auto&&... args) {
        cacheLoaderDecider_.onNewState(std::forward<decltype(args)>(args)...);
    });
    backend_.subscribeToNewState([this](auto&&... args) {
        cacheDonors_->onNewState(std::forward<decltype(args)>(args)...);
    });
    backend_.run();
}

ClusterCommunicationService::~ClusterCommunicationService()
{
    stop();
}

void
ClusterCommunicationService::stop()
{
    backend_.stop();
}

std::expected<ClusterCommunicationService::MakeResult, std::string>
ClusterCommunicationService::make(
    util::config::ClioConfigDefinition const& config,
    std::shared_ptr<BackendInterface> backend,
    std::shared_ptr<etl::SystemState> state
)
{
    auto const& cache = backend->cache();
    auto writerState = std::make_unique<etl::WriterState>(std::move(state), cache);
    auto cacheSharingState = CacheSharingState::make(config, writerState->clone());
    if (not cacheSharingState.has_value())
        return std::unexpected{std::move(cacheSharingState).error()};
    auto const cacheSharingStatePtr =
        std::make_shared<CacheSharingState const>(std::move(cacheSharingState).value());

    auto cacheLoadingState = std::make_unique<data::cache::LedgerCacheLoadingState>(cache);
    if (not config.get<bool>("cache.limit_load_in_cluster")) {
        cacheLoadingState->allowLoading();
    }
    auto cacheLoadingStateClone = cacheLoadingState->clone();
    auto const cacheDonors = std::make_shared<CacheDonors>();
    return MakeResult{
        .service = std::make_unique<ClusterCommunicationService>(
            std::move(backend),
            std::move(writerState),
            std::move(cacheLoadingState),
            cacheSharingStatePtr,
            cacheDonors
        ),
        .cacheLoadingState = std::move(cacheLoadingStateClone),
        .cacheSharingState = cacheSharingStatePtr,
        .cacheDonors = cacheDonors,
    };
}

}  // namespace cluster
