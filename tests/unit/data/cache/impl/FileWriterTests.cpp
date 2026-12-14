#include "data/cache/impl/FileWriter.hpp"
#include "util/TmpFile.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <fstream>
#include <ios>
#include <iterator>
#include <span>
#include <string>
#include <string_view>

using namespace data::cache::impl;
using namespace std::string_view_literals;

namespace {

[[nodiscard]] std::span<std::byte const>
asBytes(std::string_view s)
{
    return std::as_bytes(std::span{s});
}

}  // namespace

struct FileWriterTest : ::testing::Test {
    TmpFile tmpFile = TmpFile::empty();

    [[nodiscard]] static std::string
    readFileContents(std::string const& path)
    {
        std::ifstream file{path, std::ios::binary};
        return std::string{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
    }
};

TEST_F(FileWriterTest, OpenInNonexistentDirectoryFails)
{
    std::string const path = "/nonexistent_clio_test_dir/file.bin";
    auto const writer = FileWriter::open(path);
    ASSERT_FALSE(writer.has_value());
    EXPECT_NE(writer.error().find(path), std::string::npos) << writer.error();
}

TEST_F(FileWriterTest, WriteAndClose)
{
    auto writer = FileWriter::open(tmpFile.path);
    ASSERT_TRUE(writer.has_value()) << writer.error();

    auto const writeResult = writer->write(asBytes("a\0b\xFF"sv));
    ASSERT_TRUE(writeResult.has_value()) << writeResult.error();
    auto const closeResult = writer->close();
    ASSERT_TRUE(closeResult.has_value()) << closeResult.error();

    EXPECT_EQ(readFileContents(tmpFile.path), "a\0b\xFF"sv);
}

TEST_F(FileWriterTest, TruncatesExistingFile)
{
    TmpFile const existing{"some old and long content"};

    auto writer = FileWriter::open(existing.path);
    ASSERT_TRUE(writer.has_value()) << writer.error();
    ASSERT_TRUE(writer->write(asBytes("new")).has_value());
    ASSERT_TRUE(writer->close().has_value());

    EXPECT_EQ(readFileContents(existing.path), "new");
}

TEST_F(FileWriterTest, MultipleWritesInOrder)
{
    auto writer = FileWriter::open(tmpFile.path);
    ASSERT_TRUE(writer.has_value()) << writer.error();
    ASSERT_TRUE(writer->write(asBytes("first,")).has_value());
    ASSERT_TRUE(writer->write(asBytes("")).has_value());
    ASSERT_TRUE(writer->write(asBytes("second,")).has_value());
    ASSERT_TRUE(writer->write(asBytes("third")).has_value());
    ASSERT_TRUE(writer->close().has_value());

    EXPECT_EQ(readFileContents(tmpFile.path), "first,second,third");
}
