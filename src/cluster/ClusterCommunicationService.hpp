#pragma once

#include "cluster/Backend.hpp"
#include "cluster/CacheDonors.hpp"
#include "cluster/CacheLoaderDecider.hpp"
#include "cluster/CacheSharingState.hpp"
#include "cluster/Concepts.hpp"
#include "cluster/Metrics.hpp"
#include "cluster/WriterDecider.hpp"
#include "data/BackendInterface.hpp"
#include "data/cache/LedgerCacheLoadingState.hpp"
#include "etl/SystemState.hpp"
#include "etl/WriterState.hpp"
#include "util/config/ConfigDefinition.hpp"

#include <boost/asio/cancellation_signal.hpp>
#include <boost/asio/spawn.hpp>
#include <boost/asio/strand.hpp>
#include <boost/asio/thread_pool.hpp>
#include <boost/uuid/uuid.hpp>

#include <chrono>
#include <expected>
#include <memory>
#include <string>

namespace cluster {

/**
 * @brief Service to post and read messages to/from the cluster. It uses a backend to communicate
 * with the cluster.
 */
class ClusterCommunicationService : public ClusterCommunicationServiceTag {
    // TODO: Use util::async::CoroExecutionContext after https://github.com/XRPLF/clio/issues/1973
    // is implemented
    boost::asio::thread_pool ctx_{1};
    Backend backend_;
    Metrics metrics_;
    WriterDecider writerDecider_;
    CacheLoaderDecider cacheLoaderDecider_;
    std::shared_ptr<CacheDonors> cacheDonors_;

public:
    /**
     * @brief Default interval for reading other nodes' state from the cluster.
     */
    static constexpr std::chrono::milliseconds kDefaultReadInterval{1000};

    /**
     * @brief Default interval for writing this node's state to the cluster.
     */
    static constexpr std::chrono::milliseconds kDefaultWriteInterval{1000};

    /**
     * @brief Construct a new Cluster Communication Service object.
     *
     * @param backend The backend to use for communication.
     * @param writerState The state showing whether clio is writing to the database.
     * @param cacheLoadingState State controlling cache loading permission for this node.
     * @param cacheSharingState State deciding whether this node advertises itself as a cache
     * source.
     * @param cacheDonors The donor list the service updates on every cluster read.
     * @param readInterval The interval to read messages from the cluster.
     * @param writeInterval The interval to write messages to the cluster.
     */
    ClusterCommunicationService(
        std::shared_ptr<data::BackendInterface> backend,
        std::unique_ptr<etl::WriterStateInterface> writerState,
        std::unique_ptr<data::cache::LedgerCacheLoadingStateInterface> cacheLoadingState,
        std::shared_ptr<CacheSharingState const> cacheSharingState,
        std::shared_ptr<CacheDonors> cacheDonors,
        std::chrono::steady_clock::duration readInterval = kDefaultReadInterval,
        std::chrono::steady_clock::duration writeInterval = kDefaultWriteInterval
    );

    /**
     * @brief Destroy the service, stopping all cluster communication.
     */
    ~ClusterCommunicationService() override;

    ClusterCommunicationService(ClusterCommunicationService&&) = delete;
    ClusterCommunicationService(ClusterCommunicationService const&) = delete;
    ClusterCommunicationService&
    operator=(ClusterCommunicationService&&) = delete;
    ClusterCommunicationService&
    operator=(ClusterCommunicationService const&) = delete;

    /**
     * @brief Start the service.
     */
    void
    run();

    /**
     * @brief Stop the service.
     */
    void
    stop();

    /**
     * @brief Result of ClusterCommunicationService::make().
     *
     * The @c cacheLoadingState is a clone whose allowLoading() is connected to the state owned by
     * the service, so the caller can pass it to the cache loader.
     *
     * The @c cacheSharingState is the same instance the service uses to advertise this node as a
     * cache source, so the caller can pass it to the handler serving the cache to other nodes.
     *
     * The @c cacheDonors is the donor list the service updates on every cluster read, so the caller
     * can pass it to the cache loader.
     */
    struct MakeResult {
        std::unique_ptr<ClusterCommunicationService> service;  ///< The constructed service
        std::unique_ptr<data::cache::LedgerCacheLoadingStateInterface const>
            cacheLoadingState;  ///< Clone of cache loading state for use by the cache loader
        /// Cache sharing state shared with the service, for use by the cache serving handler
        std::shared_ptr<CacheSharingState const> cacheSharingState;
        /// Donor list fed by the service, for use by the cache loader; unused until loading the
        /// cache over the network is implemented
        std::shared_ptr<CacheDonorsInterface const> cacheDonors;
    };

    /**
     * @brief Factory method: construct the service and return a cache loading state for the caller.
     *
     * Reads the @c cache.limit_load_in_cluster config flag: if true, loading is immediately
     * allowed (single-node mode); if false, the cluster will gate permission via
     * CacheLoaderDecider.
     *
     * Builds the cache sharing state from the @c cache.share section with
     * CacheSharingState::make().
     *
     * @param config The application configuration
     * @param backend The data backend
     * @param state The shared ETL system state
     * @return A MakeResult containing the service, a cache loading state clone, the cache sharing
     * state and the cache donor list; or an error message if the cache sharing configuration is
     * invalid or the advertised address can't be resolved
     */
    static std::expected<MakeResult, std::string>
    make(
        util::config::ClioConfigDefinition const& config,
        std::shared_ptr<BackendInterface> backend,
        std::shared_ptr<etl::SystemState> state
    );
};

}  // namespace cluster
