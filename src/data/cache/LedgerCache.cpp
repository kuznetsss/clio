#include "data/cache/LedgerCache.hpp"

#include "data/Types.hpp"
#include "data/cache/Types.hpp"
#include "data/cache/impl/File.hpp"
#include "data/cache/impl/LedgerCacheFileV1.hpp"
#include "etl/Models.hpp"
#include "util/Assert.hpp"

#include <fmt/format.h>
#include <xrpl/basics/base_uint.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <expected>
#include <map>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <utility>
#include <vector>

namespace data::cache {

namespace {

/**
 * @brief Read a cache file in any supported format: try v2 first, then v1.
 *
 * Each reader checks the version first, so a file in the other format is rejected without reading
 * it. Deleted objects of a v1 file are dropped: the v2 format doesn't store them either.
 *
 * @param path The path of the cache file
 * @param minLatestSequence The minimum acceptable latest sequence of the file
 * @return The decoded cache; an error with the reason from each reader if neither accepts the file
 */
std::expected<impl::File::Data, std::string>
readCacheFile(std::string const& path, uint32_t minLatestSequence)
{
    auto v2 = impl::File::read(path, minLatestSequence);
    if (v2.has_value())
        return v2;

    auto v1 = impl::LedgerCacheFileV1{path}.read(minLatestSequence);
    if (v1.has_value())
        return impl::File::Data{.latestSeq = v1->latestSeq, .map = std::move(v1->map)};

    return std::unexpected{
        fmt::format("Failed to load cache file as v2 ({}) or as v1 ({})", v2.error(), v1.error())
    };
}

}  // namespace

uint32_t
LedgerCache::latestLedgerSequence() const
{
    std::shared_lock const lck{mtx_};
    return latestSeq_;
}

void
LedgerCache::waitUntilCacheContainsSeq(uint32_t seq)
{
    if (disabled_)
        return;

    std::unique_lock lock(mtx_);
    cv_.wait(lock, [this, seq] { return latestSeq_ >= seq; });
}

void
LedgerCache::update(std::vector<LedgerObject> const& objs, uint32_t seq, bool isBackground)
{
    if (disabled_)
        return;

    {
        std::scoped_lock const lck{mtx_};
        if (seq > latestSeq_) {
            ASSERT(
                seq == latestSeq_ + 1 || latestSeq_ == 0,
                "New sequence must be either next or first. seq = {}, latestSeq_ = {}",
                seq,
                latestSeq_
            );
            latestSeq_ = seq;
        }
        for (auto const& obj : objs) {
            if (!obj.blob.empty()) {
                if (isBackground && deletes_.contains(obj.key))
                    continue;

                auto& e = map_[obj.key];
                if (seq > e.seq) {
                    e = {.seq = seq, .blob = obj.blob};
                }
            } else {
                map_.erase(obj.key);
                if (!full_ && !isBackground)
                    deletes_.insert(obj.key);
            }
        }
        cv_.notify_all();
    }
}

void
LedgerCache::update(std::vector<etl::model::Object> const& objs, uint32_t seq)
{
    if (disabled_)
        return;

    std::scoped_lock const lck{mtx_};
    if (seq > latestSeq_) {
        ASSERT(
            seq == latestSeq_ + 1 || latestSeq_ == 0,
            "New sequence must be either next or first. seq = {}, latestSeq_ = {}",
            seq,
            latestSeq_
        );
        latestSeq_ = seq;
    }

    deleted_.clear();  // previous update's deletes no longer needed

    for (auto const& obj : objs) {
        if (!obj.data.empty()) {
            auto& e = map_[obj.key];
            if (seq > e.seq)
                e = {.seq = seq, .blob = obj.data};
        } else {
            if (map_.contains(obj.key))
                deleted_[obj.key] = map_[obj.key];

            map_.erase(obj.key);
            if (!full_)
                deletes_.insert(obj.key);
        }
    }
    cv_.notify_all();
}

std::optional<LedgerObject>
LedgerCache::getSuccessor(xrpl::uint256 const& key, uint32_t seq) const
{
    if (disabled_ or not full_)
        return {};

    std::shared_lock const lck{mtx_};
    ++successorReqCounter_.get();
    if (seq != latestSeq_)
        return {};
    auto const e = map_.upper_bound(key);
    if (e == map_.end())
        return {};
    ++successorHitCounter_.get();
    return {{.key = e->first, .blob = e->second.blob}};
}

std::optional<LedgerObject>
LedgerCache::getPredecessor(xrpl::uint256 const& key, uint32_t seq) const
{
    if (disabled_ or not full_)
        return {};

    std::shared_lock const lck{mtx_};
    if (seq != latestSeq_)
        return {};
    auto e = map_.lower_bound(key);
    if (e == map_.begin())
        return {};
    --e;
    return {{.key = e->first, .blob = e->second.blob}};
}

std::optional<CacheChunk>
LedgerCache::getChunk(std::optional<xrpl::uint256> const& after) const
{
    std::shared_lock const lck{mtx_};
    if (disabled_ or not full_)
        return std::nullopt;

    CacheChunk chunk{.latestSeq = latestSeq_, .entries = {}};
    chunk.entries.reserve(std::min(kChunkSize, map_.size()));

    auto it = after.has_value() ? map_.upper_bound(*after) : map_.begin();
    for (; it != map_.end() and chunk.entries.size() < kChunkSize; ++it)
        chunk.entries.push_back({.key = it->first, .entry = it->second});

    return chunk;
}

std::optional<Blob>
LedgerCache::get(xrpl::uint256 const& key, uint32_t seq) const
{
    if (disabled_)
        return {};

    std::shared_lock const lck{mtx_};
    if (seq > latestSeq_)
        return {};
    ++objectReqCounter_.get();
    auto const e = map_.find(key);
    if (e == map_.end())
        return {};
    if (seq < e->second.seq)
        return {};
    ++objectHitCounter_.get();
    return {e->second.blob};
}

std::optional<Blob>
LedgerCache::getDeleted(xrpl::uint256 const& key, uint32_t seq) const
{
    if (disabled_)
        return std::nullopt;

    std::shared_lock const lck{mtx_};
    if (seq > latestSeq_)
        return std::nullopt;

    ++objectReqCounter_.get();

    auto const e = deleted_.find(key);
    if (e == deleted_.end())
        return std::nullopt;

    if (seq < e->second.seq)
        return std::nullopt;

    ++objectHitCounter_.get();
    return {e->second.blob};
}

void
LedgerCache::setDisabled()
{
    disabled_ = true;
}

bool
LedgerCache::isDisabled() const
{
    return disabled_;
}

void
LedgerCache::setFull()
{
    if (disabled_)
        return;

    full_ = true;
    isCurrentlyLoading_ = false;
    std::scoped_lock const lck{mtx_};
    deletes_.clear();
}

bool
LedgerCache::isFull() const
{
    return full_;
}

size_t
LedgerCache::size() const
{
    std::shared_lock const lck{mtx_};
    return map_.size();
}

float
LedgerCache::getObjectHitRate() const
{
    if (objectReqCounter_.get().value() == 0u)
        return 1;
    return static_cast<float>(objectHitCounter_.get().value()) / objectReqCounter_.get().value();
}

float
LedgerCache::getSuccessorHitRate() const
{
    if (successorReqCounter_.get().value() == 0u)
        return 1;
    return static_cast<float>(successorHitCounter_.get().value()) /
        successorReqCounter_.get().value();
}

std::expected<void, std::string>
LedgerCache::saveToFile(std::string const& path) const
{
    if (not isFull()) {
        return std::unexpected{"Ledger cache is not full"};
    }

    // One lock for the whole save keeps the map, and so the chunk count, fixed while ETL runs
    std::shared_lock const lock{mtx_};
    auto const numChunks = static_cast<std::uint32_t>((map_.size() + kChunkSize - 1) / kChunkSize);
    auto writer = impl::File::Writer::create(path, latestSeq_, numChunks);
    if (not writer.has_value())
        return std::unexpected{std::move(writer).error()};

    // Chunks are written until the map is exhausted, so every entry is saved; the writer asserts
    // that the number of chunks matches numChunks
    std::vector<KeyValue> chunk;
    chunk.reserve(std::min(kChunkSize, map_.size()));
    for (auto it = map_.begin(); it != map_.end();) {
        chunk.clear();
        for (; it != map_.end() and chunk.size() < kChunkSize; ++it)
            chunk.push_back({.key = it->first, .entry = it->second});

        if (auto const result = writer->writeChunk(chunk); not result.has_value())
            return std::unexpected{result.error()};
    }

    return std::move(writer).value().finish();
}

std::expected<void, std::string>
LedgerCache::loadFromFile(std::string const& path, uint32_t minLatestSequence)
{
    auto data = readCacheFile(path, minLatestSequence);
    if (not data.has_value()) {
        return std::unexpected(std::move(data).error());
    }
    auto [latestSeq, map] = std::move(data).value();
    std::unique_lock const lock{mtx_};
    latestSeq_ = latestSeq;
    map_ = std::move(map);
    deleted_.clear();
    full_ = true;
    return {};
}

void
LedgerCache::startLoading()
{
    isCurrentlyLoading_ = true;
}

bool
LedgerCache::isCurrentlyLoading() const
{
    return isCurrentlyLoading_;
}

}  // namespace data::cache
