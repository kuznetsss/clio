#pragma once

#include "cluster/Backend.hpp"
#include "cluster/CacheSource.hpp"
#include "cluster/ClioNode.hpp"
#include "util/Mutex.hpp"

#include <boost/uuid/uuid.hpp>

#include <memory>
#include <vector>

namespace cluster {

/**
 * @brief Another cluster node advertising itself as a cache source.
 */
struct CacheDonor {
    boost::uuids::uuid uuid;  ///< The UUID of the donor node
    CacheSource source;       ///< Where and how to load the ledger cache from the donor node

    bool
    operator==(CacheDonor const&) const = default;
};

/**
 * @brief Read access to the list of cache donors in the cluster.
 */
class CacheDonorsInterface {
public:
    virtual ~CacheDonorsInterface() = default;

    /**
     * @brief Get the other cluster nodes currently advertising a cache source.
     *
     * @return The donors as of the last cluster read, in the order they were read from the
     * database; empty if the last read failed or no read happened yet
     */
    [[nodiscard]] virtual std::vector<CacheDonor>
    get() const = 0;
};

/**
 * @brief Keeps the list of other cluster nodes currently advertising a cache source.
 *
 * The list is updated from the cluster state on every cluster read and represents the result of
 * the last read only.
 *
 * @note Thread safe: onNewState() is called from the cluster thread while get() may be called from
 * any other thread.
 */
class CacheDonors : public CacheDonorsInterface {
    util::Mutex<std::vector<CacheDonor>> donors_;

public:
    /**
     * @brief Replace the donor list using new cluster state.
     *
     * On a successful read the list is replaced with every node other than this one that advertises
     * a cache source, keeping the database order.
     *
     * On a failed read the list is cleared: the list represents the last database read, not the
     * donors seen at some earlier point.
     *
     * Runs inline on the calling thread.
     *
     * @param selfId The UUID of this node; it is never included in the list
     * @param clusterData Shared pointer to the current cluster data; may hold an error if the read
     * failed
     */
    void
    onNewState(ClioNode::CUuid selfId, std::shared_ptr<Backend::ClusterData const> clusterData);

    /**
     * @brief Get the other cluster nodes currently advertising a cache source.
     *
     * @return A copy of the donor list as of the last cluster read
     */
    [[nodiscard]] std::vector<CacheDonor>
    get() const override;
};

}  // namespace cluster
