#include "cluster/CacheDonors.hpp"

#include "cluster/Backend.hpp"
#include "cluster/ClioNode.hpp"

#include <memory>
#include <utility>
#include <vector>

namespace cluster {

void
CacheDonors::onNewState(
    ClioNode::CUuid selfId,
    std::shared_ptr<Backend::ClusterData const> clusterData
)
{
    std::vector<CacheDonor> newDonors;
    if (clusterData->has_value()) {
        for (auto const& node : clusterData->value()) {
            if (node.cacheSource.has_value() and *node.uuid != *selfId)
                newDonors.push_back(CacheDonor{.uuid = *node.uuid, .source = *node.cacheSource});
        }
    }

    *donors_.lock() = std::move(newDonors);
}

std::vector<CacheDonor>
CacheDonors::get() const
{
    return *donors_.lock();
}

}  // namespace cluster
