#pragma once

#include "cluster/CacheSharingState.hpp"
#include "cluster/CacheSource.hpp"
#include "data/cache/LedgerCacheLoadingState.hpp"
#include "etl/WriterState.hpp"

#include <boost/json/conversion.hpp>
#include <boost/json/value.hpp>
#include <boost/uuid/uuid.hpp>

#include <chrono>
#include <memory>
#include <optional>

namespace cluster {

/**
 * @brief Represents a node in the cluster.
 */
struct ClioNode {
    /**
     * @brief The format of the time to store in the database.
     */
    static constexpr char const* kTimeFormat = "%Y-%m-%dT%H:%M:%SZ";

    /**
     * @brief Database role of a node in the cluster.
     *
     * Roles are used to coordinate which node writes to the database:
     * - ReadOnly: Node is configured to never write (strict read-only mode).
     * - NotWriter: Node can write but is currently not the designated writer.
     * - Writer: Node is actively writing to the database.
     * - Fallback: Node is using the fallback writer decision mechanism (slower but
     *   reliable database-based write-conflict detection).  When any non-ReadOnly node
     *   in the cluster is in this role, the entire cluster switches to fallback mode.
     * - FallbackRecovery: Node has been in Fallback long enough to attempt returning to
     *   election-based writer selection.  The node continues participating in the
     *   fallback write-race while coordinating with peers.  Once all non-ReadOnly nodes
     *   reach this role (or have already returned to election mode), the cluster exits
     *   fallback and performs a normal election.
     */
    enum class DbRole {
        ReadOnly = 0,          ///< Node never writes to the database.
        NotWriter = 1,         ///< Node can write but is not the designated writer.
        Writer = 2,            ///< Node is actively writing to the database.
        Fallback = 3,          ///< Node uses the database-based fallback writer decision.
        FallbackRecovery = 4,  ///< Node is coordinating a return from fallback to election mode.
        Max = 4,               ///< Highest valid role value; used for validation.
    };

    using Uuid = std::shared_ptr<boost::uuids::uuid>;         ///< Shared node UUID.
    using CUuid = std::shared_ptr<boost::uuids::uuid const>;  ///< Shared read-only node UUID.

    Uuid uuid;  ///< The UUID of the node.
    std::chrono::system_clock::time_point
        updateTime;                ///< The time the data about the node was last updated.
    DbRole dbRole;                 ///< The database role of the node
    bool etlStarted;               ///< Whether the ETL monitor has started on this node
    bool cacheIsFull;              ///< Whether the ledger cache is fully loaded on this node
    bool cacheIsCurrentlyLoading;  ///< Whether this node is currently loading the ledger cache
    /// Where other nodes can load the ledger cache from; present only while the node advertises
    /// itself as a cache source
    std::optional<CacheSource> cacheSource = std::nullopt;

    /**
     * @brief Create a ClioNode from writer state, cache loading state and cache sharing state.
     *
     * @param uuid The UUID of the node
     * @param writerState Read-only view of the writer state to determine the node's database role
     * @param cacheLoadingState The cache loading state to determine if cache is being loaded
     * @param cacheSharingState The cache sharing state to determine the advertised cache source
     * @return A ClioNode with the current time, role derived from writerState and cache source
     * from cacheSharingState
     */
    static ClioNode
    from(
        Uuid uuid,
        etl::WriterStateViewInterface const& writerState,
        data::cache::LedgerCacheLoadingStateInterface const& cacheLoadingState,
        CacheSharingState const& cacheSharingState
    );
};

/**
 * @brief Convert a ClioNode to a JSON object.
 *
 * The UUID is not serialized; it is stored separately in the database.
 *
 * @param jv The JSON value to populate
 * @param node The node to convert
 */
void
tag_invoke(boost::json::value_from_tag, boost::json::value& jv, ClioNode const& node);

/**
 * @brief Convert a JSON object to a ClioNode.
 *
 * Missing optional fields get backward compatible defaults. The UUID of the result is a fresh empty
 * UUID that the caller is expected to fill. A missing or malformed `cache_source` results in
 * `cacheSource` being `std::nullopt` and never fails the conversion.
 *
 * @param jv The JSON value to convert
 * @return The converted ClioNode
 * @throws std::runtime_error if the update time cannot be parsed, db_role exceeds DbRole::Max,
 * or a field is missing or mistyped
 */
ClioNode
tag_invoke(boost::json::value_to_tag<ClioNode>, boost::json::value const& jv);

}  // namespace cluster
