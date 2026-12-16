#include "data/Types.hpp"
#include "data/cache/LedgerCache.hpp"
#include "data/cache/LedgerCacheInterface.hpp"
#include "data/cache/Types.hpp"
#include "data/cache/impl/File.hpp"
#include "data/cache/impl/LedgerCacheFileV1.hpp"
#include "etl/Models.hpp"
#include "util/MockPrometheus.hpp"
#include "util/TmpFile.hpp"
#include "util/prometheus/Bool.hpp"

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <xrpl/basics/base_uint.h>

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <ios>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

using namespace data::cache;

struct LedgerCacheTest : util::prometheus::WithPrometheus {
    LedgerCache cache;
};

TEST_F(LedgerCacheTest, defaultState)
{
    EXPECT_FALSE(cache.isDisabled());
    EXPECT_FALSE(cache.isFull());
    EXPECT_FALSE(cache.isCurrentlyLoading());
    EXPECT_EQ(cache.size(), 0u);
    EXPECT_EQ(cache.latestLedgerSequence(), 0u);
}

TEST_F(LedgerCacheTest, startLoadingSetsIsCurrentlyLoading)
{
    EXPECT_FALSE(cache.isCurrentlyLoading());
    cache.startLoading();
    EXPECT_TRUE(cache.isCurrentlyLoading());
}

TEST_F(LedgerCacheTest, setFullResetsIsCurrentlyLoading)
{
    cache.startLoading();
    ASSERT_TRUE(cache.isCurrentlyLoading());
    cache.setFull();
    EXPECT_FALSE(cache.isCurrentlyLoading());
}

struct LedgerCachePrometheusMetricTest : util::prometheus::WithMockPrometheus {
    LedgerCache cache;
};

TEST_F(LedgerCachePrometheusMetricTest, setDisabled)
{
    auto& disabledMock = makeMock<util::prometheus::Bool>("ledger_cache_disabled", {});

    EXPECT_CALL(disabledMock, set(1));
    cache.setDisabled();

    EXPECT_CALL(disabledMock, value()).WillOnce(testing::Return(1));
    EXPECT_TRUE(cache.isDisabled());
}

TEST_F(LedgerCachePrometheusMetricTest, setFull)
{
    auto& fullMock = makeMock<util::prometheus::Bool>("ledger_cache_full", {});
    auto& disabledMock = makeMock<util::prometheus::Bool>("ledger_cache_disabled", {});
    auto& loadingMock = makeMock<util::prometheus::Bool>("ledger_cache_is_currently_loading", {});

    EXPECT_CALL(disabledMock, value()).WillOnce(testing::Return(0));
    EXPECT_CALL(fullMock, set(1));
    EXPECT_CALL(loadingMock, set(0));
    cache.setFull();

    EXPECT_CALL(fullMock, value()).WillOnce(testing::Return(1));
    EXPECT_TRUE(cache.isFull());
}

TEST_F(LedgerCachePrometheusMetricTest, startLoading)
{
    auto& loadingMock = makeMock<util::prometheus::Bool>("ledger_cache_is_currently_loading", {});

    EXPECT_CALL(loadingMock, set(1));
    cache.startLoading();

    EXPECT_CALL(loadingMock, value()).WillOnce(testing::Return(1));
    EXPECT_TRUE(cache.isCurrentlyLoading());
}

struct LedgerCacheSaveLoadTest : LedgerCacheTest {
    xrpl::uint256 const key1{1};
    xrpl::uint256 const key2{2};
    std::vector<etl::model::Object> const objs{
        etl::model::Object{
            .key = key1,
            .keyRaw = {},
            .data = {1, 2, 3, 4, 5},
            .dataRaw = {},
            .successor = {},
            .predecessor = {},
            .type = {},
        },
        etl::model::Object{
            .key = key2,
            .keyRaw = {},
            .data = {6, 7, 8, 9, 10},
            .dataRaw = {},
            .successor = {},
            .predecessor = {},
            .type = {},
        },
    };
    uint32_t const kLedgerSeq = 100;
};

TEST_F(LedgerCacheSaveLoadTest, saveToFileFailsWhenCacheNotFull)
{
    auto const tmpFile = TmpFile::empty();
    ASSERT_FALSE(cache.isFull());
    auto const result = cache.saveToFile(tmpFile.path);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), "Ledger cache is not full");
}

TEST_F(LedgerCacheSaveLoadTest, saveAndLoadFromFile)
{
    cache.update(objs, kLedgerSeq);
    cache.setFull();

    ASSERT_TRUE(cache.isFull());
    EXPECT_EQ(cache.size(), 2u);
    EXPECT_EQ(cache.latestLedgerSequence(), kLedgerSeq);

    auto const blob1 = cache.get(key1, kLedgerSeq);
    ASSERT_TRUE(blob1.has_value());
    EXPECT_EQ(blob1.value(), objs.front().data);  // NOLINT(bugprone-unchecked-optional-access)

    auto const blob2 = cache.get(key2, kLedgerSeq);
    ASSERT_TRUE(blob2.has_value());
    EXPECT_EQ(blob2.value(), objs.back().data);  // NOLINT(bugprone-unchecked-optional-access)

    auto const tmpFile = TmpFile::empty();
    auto const saveResult = cache.saveToFile(tmpFile.path);
    ASSERT_TRUE(saveResult.has_value()) << "Save failed: " << saveResult.error();

    LedgerCache newCache;
    auto const loadResult = newCache.loadFromFile(tmpFile.path, 0);
    ASSERT_TRUE(loadResult.has_value()) << "Load failed: " << loadResult.error();

    EXPECT_TRUE(newCache.isFull());
    EXPECT_EQ(newCache.size(), 2u);
    EXPECT_EQ(newCache.latestLedgerSequence(), kLedgerSeq);

    auto const loadedBlob1 = newCache.get(key1, kLedgerSeq);
    ASSERT_TRUE(loadedBlob1.has_value());
    EXPECT_EQ(loadedBlob1.value(), blob1);  // NOLINT(bugprone-unchecked-optional-access)

    auto const loadedBlob2 = newCache.get(key2, kLedgerSeq);
    ASSERT_TRUE(loadedBlob2.has_value());
    EXPECT_EQ(loadedBlob2.value(), blob2);  // NOLINT(bugprone-unchecked-optional-access)

    EXPECT_EQ(newCache.latestLedgerSequence(), cache.latestLedgerSequence());
}

TEST_F(LedgerCacheSaveLoadTest, saveAndLoadFromFileDropsDeletedObjects)
{
    cache.update(objs, kLedgerSeq - 1);

    auto objsCopy = objs;
    objsCopy.front().data = {};

    cache.update(objsCopy, kLedgerSeq);
    cache.setFull();

    // Verify deleted object is accessible via getDeleted
    auto const blob1 = cache.get(key1, kLedgerSeq);
    ASSERT_FALSE(blob1.has_value());

    auto const blob2 = cache.get(key2, kLedgerSeq);
    ASSERT_TRUE(blob2.has_value());
    EXPECT_EQ(blob2.value(), objs.back().data);  // NOLINT(bugprone-unchecked-optional-access)

    auto const deletedBlob = cache.getDeleted(key1, kLedgerSeq - 1);
    ASSERT_TRUE(deletedBlob.has_value());
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
    EXPECT_EQ(deletedBlob.value(), objs.front().data);

    // Save and load
    auto const tmpFile = TmpFile::empty();
    auto saveResult = cache.saveToFile(tmpFile.path);
    ASSERT_TRUE(saveResult.has_value()) << "Save failed: " << saveResult.error();

    LedgerCache newCache;
    auto loadResult = newCache.loadFromFile(tmpFile.path, 0);
    ASSERT_TRUE(loadResult.has_value()) << "Load failed: " << loadResult.error();

    // The v2 file doesn't store deleted objects
    EXPECT_FALSE(newCache.getDeleted(key1, kLedgerSeq - 1).has_value());

    // Verify active object
    auto const loadedBlob1 = newCache.get(key1, kLedgerSeq);
    ASSERT_FALSE(loadedBlob1.has_value());

    auto const loadedBlob2 = newCache.get(key2, kLedgerSeq);
    ASSERT_TRUE(loadedBlob2.has_value());
    EXPECT_EQ(loadedBlob2.value(), blob2);  // NOLINT(bugprone-unchecked-optional-access)

    EXPECT_EQ(newCache.size(), 1u);
    EXPECT_TRUE(newCache.isFull());
    EXPECT_EQ(newCache.latestLedgerSequence(), cache.latestLedgerSequence());
}

TEST_F(LedgerCacheTest, SaveFailedDueToFilePermissions)
{
    cache.setFull();
    auto const result = cache.saveToFile("/");
    ASSERT_FALSE(result.has_value());
    EXPECT_FALSE(result.error().empty());
}

TEST_F(LedgerCacheTest, loadFromNonExistentFileReturnsError)
{
    auto const result = cache.loadFromFile("/nonexistent/path/cache.dat", 0);
    ASSERT_FALSE(result.has_value());
    EXPECT_FALSE(result.error().empty());
}

TEST_F(LedgerCacheSaveLoadTest, RejectOldCacheFile)
{
    uint32_t const cacheSeq = 100;
    cache.update(objs, cacheSeq);
    cache.setFull();

    auto const tmpFile = TmpFile::empty();
    auto const saveResult = cache.saveToFile(tmpFile.path);
    ASSERT_TRUE(saveResult.has_value());

    LedgerCache newCache;
    auto const loadResult = newCache.loadFromFile(tmpFile.path, cacheSeq + 1);
    ASSERT_FALSE(loadResult.has_value());
    EXPECT_THAT(loadResult.error(), ::testing::HasSubstr("lower than the minimum"));
}

TEST_F(LedgerCacheSaveLoadTest, AcceptRecentCacheFile)
{
    uint32_t const cacheSeq = 100;
    cache.update(objs, cacheSeq);
    cache.setFull();

    auto const tmpFile = TmpFile::empty();
    auto const saveResult = cache.saveToFile(tmpFile.path);
    ASSERT_TRUE(saveResult.has_value());

    LedgerCache newCache;
    auto const loadResult = newCache.loadFromFile(tmpFile.path, cacheSeq - 1);
    ASSERT_TRUE(loadResult.has_value());
    EXPECT_EQ(newCache.latestLedgerSequence(), cacheSeq);
}

struct LedgerCacheGetChunkTest : LedgerCacheTest {
    static constexpr uint32_t kLedgerSeq = 100;

    /**
     * @brief Fill the cache with objects whose keys are 1, 3, 5, ... (2 * count - 1).
     *
     * Odd keys leave gaps so tests can use keys that are not in the cache.
     *
     * @param count The number of objects to add
     * @param markFull Whether to mark the cache as full after the update
     * @return The expected cache entries in ascending key order
     */
    std::vector<KeyValue>
    fill(std::size_t count, bool markFull = true)
    {
        std::vector<etl::model::Object> objs;
        std::vector<KeyValue> expected;
        objs.reserve(count);
        expected.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            xrpl::uint256 const key{(2 * i) + 1};
            data::Blob const blob{
                static_cast<unsigned char>(i),
                static_cast<unsigned char>(i >> 8),
            };
            objs.push_back(
                etl::model::Object{
                    .key = key,
                    .keyRaw = {},
                    .data = blob,
                    .dataRaw = {},
                    .successor = {},
                    .predecessor = {},
                    .type = {},
                }
            );
            expected.push_back({.key = key, .entry = {.seq = kLedgerSeq, .blob = blob}});
        }
        cache.update(objs, kLedgerSeq);
        if (markFull)
            cache.setFull();
        return expected;
    }
};

TEST_F(LedgerCacheGetChunkTest, notFullReturnsNullopt)
{
    fill(3, false);
    ASSERT_FALSE(cache.isFull());
    EXPECT_FALSE(cache.getChunk(std::nullopt).has_value());
}

TEST_F(LedgerCacheGetChunkTest, disabledReturnsNullopt)
{
    fill(3);
    cache.setDisabled();
    ASSERT_TRUE(cache.isFull());
    EXPECT_FALSE(cache.getChunk(std::nullopt).has_value());
    EXPECT_FALSE(cache.getChunk(xrpl::uint256{1}).has_value());
}

TEST_F(LedgerCacheGetChunkTest, emptyFullCacheReturnsEmptyChunk)
{
    cache.update(std::vector<etl::model::Object>{}, kLedgerSeq);
    cache.setFull();

    auto const chunk = cache.getChunk(std::nullopt);
    ASSERT_TRUE(chunk.has_value());
    EXPECT_EQ(*chunk, (CacheChunk{.latestSeq = kLedgerSeq, .entries = {}}));
}

TEST_F(LedgerCacheGetChunkTest, noAfterReturnsEntriesFromBeginning)
{
    auto const expected = fill(5);

    auto const chunk = cache.getChunk(std::nullopt);
    ASSERT_TRUE(chunk.has_value());
    EXPECT_EQ(chunk->latestSeq, kLedgerSeq);
    EXPECT_EQ(chunk->latestSeq, cache.latestLedgerSequence());
    EXPECT_EQ(chunk->entries, expected);
}

TEST_F(LedgerCacheGetChunkTest, afterExistingKeyReturnsEntriesStrictlyAfter)
{
    auto const expected = fill(5);

    auto const chunk = cache.getChunk(expected[2].key);
    ASSERT_TRUE(chunk.has_value());
    EXPECT_EQ(chunk->latestSeq, kLedgerSeq);
    EXPECT_EQ(chunk->entries, std::vector<KeyValue>(expected.begin() + 3, expected.end()));
}

TEST_F(LedgerCacheGetChunkTest, afterMissingKeyBetweenKeysReturnsEntriesFromNextKey)
{
    auto const expected = fill(5);

    // Keys are 1, 3, 5, 7, 9; key 4 is not in the cache
    auto const chunk = cache.getChunk(xrpl::uint256{4});
    ASSERT_TRUE(chunk.has_value());
    EXPECT_EQ(chunk->entries, std::vector<KeyValue>(expected.begin() + 2, expected.end()));
}

TEST_F(LedgerCacheGetChunkTest, afterMissingKeyBeforeFirstKeyReturnsAllEntries)
{
    auto const expected = fill(5);

    // Key 0 is smaller than the first key 1
    auto const chunk = cache.getChunk(xrpl::uint256{0});
    ASSERT_TRUE(chunk.has_value());
    EXPECT_EQ(chunk->entries, expected);
}

TEST_F(LedgerCacheGetChunkTest, afterLastKeyReturnsEmptyEntries)
{
    auto const expected = fill(5);

    auto const chunk = cache.getChunk(expected.back().key);
    ASSERT_TRUE(chunk.has_value());
    EXPECT_EQ(chunk->latestSeq, kLedgerSeq);
    EXPECT_TRUE(chunk->entries.empty());
}

TEST_F(LedgerCacheGetChunkTest, afterKeyGreaterThanLastKeyReturnsEmptyEntries)
{
    fill(5);

    auto const chunk = cache.getChunk(xrpl::uint256{1000});
    ASSERT_TRUE(chunk.has_value());
    EXPECT_EQ(chunk->latestSeq, kLedgerSeq);
    EXPECT_TRUE(chunk->entries.empty());
}

TEST_F(LedgerCacheGetChunkTest, exactlyChunkSizeEntries)
{
    auto const expected = fill(LedgerCacheInterface::kChunkSize);

    auto const first = cache.getChunk(std::nullopt);
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(first->entries, expected);

    auto const second = cache.getChunk(first->entries.back().key);
    ASSERT_TRUE(second.has_value());
    EXPECT_EQ(second->latestSeq, kLedgerSeq);
    EXPECT_TRUE(second->entries.empty());
}

TEST_F(LedgerCacheGetChunkTest, moreThanChunkSizeEntriesAreSplitIntoChunks)
{
    static constexpr std::size_t kExtra = 7;
    auto const expected = fill(LedgerCacheInterface::kChunkSize + kExtra);

    auto const first = cache.getChunk(std::nullopt);
    ASSERT_TRUE(first.has_value());
    ASSERT_EQ(first->entries.size(), LedgerCacheInterface::kChunkSize);

    auto const second = cache.getChunk(first->entries.back().key);
    ASSERT_TRUE(second.has_value());
    ASSERT_EQ(second->entries.size(), kExtra);
    EXPECT_EQ(second->latestSeq, kLedgerSeq);

    auto const third = cache.getChunk(second->entries.back().key);
    ASSERT_TRUE(third.has_value());
    EXPECT_TRUE(third->entries.empty());

    std::vector<KeyValue> all = first->entries;
    all.insert(all.end(), second->entries.begin(), second->entries.end());
    EXPECT_EQ(all, expected);
}

TEST_F(LedgerCacheGetChunkTest, latestSeqFollowsCacheUpdates)
{
    auto const expected = fill(3);

    std::vector<etl::model::Object> const updates{
        etl::model::Object{
            .key = expected.front().key,
            .keyRaw = {},
            .data = {42},
            .dataRaw = {},
            .successor = {},
            .predecessor = {},
            .type = {},
        },
    };
    cache.update(updates, kLedgerSeq + 1);

    auto const chunk = cache.getChunk(std::nullopt);
    ASSERT_TRUE(chunk.has_value());
    EXPECT_EQ(chunk->latestSeq, kLedgerSeq + 1);
    EXPECT_EQ(chunk->latestSeq, cache.latestLedgerSequence());
    ASSERT_EQ(chunk->entries.size(), expected.size());
    EXPECT_EQ(
        chunk->entries.front(),
        (KeyValue{.key = expected.front().key, .entry = {.seq = kLedgerSeq + 1, .blob = {42}}})
    );
}

namespace {

[[nodiscard]] std::string
readFileContents(std::string const& path)
{
    std::ifstream file{path, std::ios::binary};
    return std::string{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
}

}  // namespace

struct LedgerCacheFileFormatTest : LedgerCacheTest {
    static constexpr uint32_t kLedgerSeq = 100;
    TmpFile tmpFile = TmpFile::empty();

    /**
     * @brief Fill the cache with objects with keys 1..count and small blobs, and mark it full.
     *
     * @param count The number of objects to add
     * @return The expected content of the cache
     */
    CacheMap
    fill(std::size_t count)
    {
        std::vector<etl::model::Object> objs;
        CacheMap expected;
        objs.reserve(count);
        for (std::size_t i = 1; i <= count; ++i) {
            xrpl::uint256 const key{i};
            data::Blob const blob{
                static_cast<unsigned char>(i),
                static_cast<unsigned char>(i >> 8),
            };
            objs.push_back(
                etl::model::Object{
                    .key = key,
                    .keyRaw = {},
                    .data = blob,
                    .dataRaw = {},
                    .successor = {},
                    .predecessor = {},
                    .type = {},
                }
            );
            expected.emplace(key, CacheEntry{.seq = kLedgerSeq, .blob = blob});
        }
        cache.update(objs, kLedgerSeq);
        cache.setFull();
        return expected;
    }

    /**
     * @brief Collect all entries of a cache through getChunk().
     *
     * @param ledgerCache The cache to read
     * @return All entries; empty if the cache is not full
     */
    static CacheMap
    entriesOf(LedgerCache const& ledgerCache)
    {
        CacheMap result;
        std::optional<xrpl::uint256> after;
        while (true) {
            auto const chunk = ledgerCache.getChunk(after);
            if (not chunk.has_value() or chunk->entries.empty())
                return result;

            for (auto const& [key, entry] : chunk->entries)
                result.emplace(key, entry);
            after = chunk->entries.back().key;
        }
    }

    void
    saveAndLoadRoundTrip(std::size_t count)
    {
        auto const expected = fill(count);

        auto const saveResult = cache.saveToFile(tmpFile.path);
        ASSERT_TRUE(saveResult.has_value()) << "Save failed: " << saveResult.error();

        LedgerCache newCache;
        auto const loadResult = newCache.loadFromFile(tmpFile.path, kLedgerSeq);
        ASSERT_TRUE(loadResult.has_value()) << "Load failed: " << loadResult.error();

        EXPECT_TRUE(newCache.isFull());
        EXPECT_EQ(newCache.latestLedgerSequence(), kLedgerSeq);
        EXPECT_EQ(newCache.size(), count);
        EXPECT_EQ(entriesOf(newCache), expected);
    }
};

TEST_F(LedgerCacheFileFormatTest, saveAndLoadMoreThanChunkSizeEntries)
{
    saveAndLoadRoundTrip((LedgerCacheInterface::kChunkSize * 2) + 3);
}

TEST_F(LedgerCacheFileFormatTest, saveAndLoadExactlyChunkSizeEntries)
{
    saveAndLoadRoundTrip(LedgerCacheInterface::kChunkSize);
}

TEST_F(LedgerCacheFileFormatTest, saveAndLoadEmptyCache)
{
    saveAndLoadRoundTrip(0);
}

TEST_F(LedgerCacheFileFormatTest, savedFileIsV2)
{
    auto const expected = fill(3);

    auto const saveResult = cache.saveToFile(tmpFile.path);
    ASSERT_TRUE(saveResult.has_value()) << "Save failed: " << saveResult.error();

    EXPECT_EQ(readFileContents(tmpFile.path).substr(0, 4), (std::string{"\x02\x00\x00\x00", 4}));

    auto const data = impl::File::read(tmpFile.path, 0);
    ASSERT_TRUE(data.has_value()) << "Read failed: " << data.error();
    EXPECT_EQ(*data, (impl::File::Data{.latestSeq = kLedgerSeq, .map = expected}));
}

TEST_F(LedgerCacheFileFormatTest, loadV1File)
{
    CacheMap const map{
        {xrpl::uint256{1}, CacheEntry{.seq = kLedgerSeq - 1, .blob = {1, 2, 3}}},
        {xrpl::uint256{2}, CacheEntry{.seq = kLedgerSeq, .blob = {4, 5}}},
    };
    CacheMap const deleted{
        {xrpl::uint256{3}, CacheEntry{.seq = kLedgerSeq - 1, .blob = {6}}},
    };
    auto const writeResult = impl::LedgerCacheFileV1{tmpFile.path}.write(
        {.latestSeq = kLedgerSeq, .map = map, .deleted = deleted}
    );
    ASSERT_TRUE(writeResult.has_value()) << "Write failed: " << writeResult.error();

    auto const loadResult = cache.loadFromFile(tmpFile.path, kLedgerSeq);
    ASSERT_TRUE(loadResult.has_value()) << "Load failed: " << loadResult.error();

    EXPECT_TRUE(cache.isFull());
    EXPECT_EQ(cache.latestLedgerSequence(), kLedgerSeq);
    EXPECT_EQ(entriesOf(cache), map);

    // Deleted objects are dropped, as for a v2 file
    EXPECT_FALSE(cache.getDeleted(xrpl::uint256{3}, kLedgerSeq).has_value());
}

TEST_F(LedgerCacheFileFormatTest, loadTooOldV1FileFails)
{
    CacheMap const map{{xrpl::uint256{1}, CacheEntry{.seq = kLedgerSeq, .blob = {1}}}};
    auto const writeResult = impl::LedgerCacheFileV1{tmpFile.path}.write(
        {.latestSeq = kLedgerSeq, .map = map, .deleted = {}}
    );
    ASSERT_TRUE(writeResult.has_value()) << "Write failed: " << writeResult.error();

    auto const loadResult = cache.loadFromFile(tmpFile.path, kLedgerSeq + 1);
    ASSERT_FALSE(loadResult.has_value());
    EXPECT_THAT(loadResult.error(), ::testing::HasSubstr("too low"));
    EXPECT_FALSE(cache.isFull());
}

TEST_F(LedgerCacheFileFormatTest, loadUnknownVersionFails)
{
    // Version 7 followed by enough bytes for both readers to get past their header reads
    TmpFile const file{std::string{"\x07\x00\x00\x00", 4} + std::string(64, '\x01')};

    auto const loadResult = cache.loadFromFile(file.path, 0);
    ASSERT_FALSE(loadResult.has_value());
    EXPECT_THAT(
        loadResult.error(),
        ::testing::AllOf(
            ::testing::HasSubstr("as v2 (Unsupported cache file version 7"),
            ::testing::HasSubstr("as v1 (Cache has wrong version: expected 1 found 7")
        )
    );
    EXPECT_FALSE(cache.isFull());
}

TEST_F(LedgerCacheFileFormatTest, loadEmptyFileFails)
{
    auto const loadResult = cache.loadFromFile(tmpFile.path, 0);
    ASSERT_FALSE(loadResult.has_value());
    EXPECT_THAT(
        loadResult.error(),
        ::testing::AllOf(
            ::testing::HasSubstr("as v2 ("),
            ::testing::HasSubstr("as v1 (Error reading cache header")
        )
    );
    EXPECT_FALSE(cache.isFull());
}

TEST_F(LedgerCacheFileFormatTest, loadTooShortFileFails)
{
    TmpFile const file{std::string{"\x02\x00", 2}};

    auto const loadResult = cache.loadFromFile(file.path, 0);
    ASSERT_FALSE(loadResult.has_value());
    EXPECT_THAT(
        loadResult.error(),
        ::testing::AllOf(
            ::testing::HasSubstr("as v2 ("),
            ::testing::HasSubstr("as v1 (Error reading cache header")
        )
    );
    EXPECT_FALSE(cache.isFull());
}
