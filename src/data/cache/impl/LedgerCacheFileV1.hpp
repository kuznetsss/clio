#pragma once

#include "data/cache/Types.hpp"
#include "data/cache/impl/InputFile.hpp"
#include "data/cache/impl/OutputFile.hpp"

#include <fmt/format.h>
#include <xrpl/basics/base_uint.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace data::cache::impl {

/**
 * @brief Reads and writes the version 1 ledger cache file format.
 */
class LedgerCacheFileV1 {
public:
    struct Header {
        uint32_t version = kVersion;
        uint32_t latestSeq{};
        uint64_t mapSize{};
        uint64_t deletedSize{};
    };

private:
    static constexpr uint32_t kVersion = 1;

    std::string path_;

public:
    template <typename T>
    struct DataBase {
        uint32_t latestSeq{0};
        T map;
        T deleted;
    };

    using DataView = DataBase<CacheMap const&>;
    using Data = DataBase<CacheMap>;

    LedgerCacheFileV1(std::string path);

    /**
     * @brief Write the data to the file in the v1 format.
     *
     * @note Production saves use the v2 format (see File); this function is kept only so tests can
     * produce v1 files. Reading v1 is kept so a cache saved by an older Clio can still be loaded.
     *
     * @param dataView The data to write
     * @return An error as a string if any
     */
    std::expected<void, std::string>
    write(DataView dataView);

    std::expected<Data, std::string>
    read(uint32_t minLatestSequence);
};

}  // namespace data::cache::impl
