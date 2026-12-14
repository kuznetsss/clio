#pragma once

#include "data/Types.hpp"

#include <xrpl/basics/base_uint.h>

#include <cstdint>
#include <map>

namespace data::cache {

/**
 * @brief An entry of the cache
 */
struct CacheEntry {
    uint32_t seq = 0;  ///< Ledger sequence at which the object was last updated
    Blob blob;         ///< Serialized ledger object data

    bool
    operator==(CacheEntry const&) const = default;
};

/**
 * @brief Map from ledger object key to its cache entry
 */
using CacheMap = std::map<xrpl::uint256, CacheEntry>;

/**
 * @brief A single cache entry together with its key; used to copy entries out of the cache
 */
struct KeyValue {
    xrpl::uint256 key;  ///< Ledger object key
    CacheEntry entry;   ///< Cache entry stored under the key

    bool
    operator==(KeyValue const&) const = default;
};

}  // namespace data::cache
