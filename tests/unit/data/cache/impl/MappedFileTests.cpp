#include "data/cache/impl/MappedFile.hpp"
#include "util/TmpFile.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <fstream>
#include <ios>
#include <span>
#include <string>
#include <string_view>
#include <utility>

using namespace data::cache::impl;
using namespace std::string_view_literals;

namespace {

[[nodiscard]] std::string_view
asString(std::span<std::byte const> bytes)
{
    return {reinterpret_cast<char const*>(bytes.data()), bytes.size()};
}

void
writeFile(std::string const& path, std::string_view contents)
{
    std::ofstream file{path, std::ios::binary | std::ios::trunc};
    file.write(contents.data(), static_cast<std::streamsize>(contents.size()));
}

}  // namespace

TEST(MappedFileTest, NonexistentFileFails)
{
    std::string const path = "/nonexistent_clio_test_dir/file.bin";
    auto const file = MappedFile::open(path);
    ASSERT_FALSE(file.has_value());
    EXPECT_NE(file.error().find(path), std::string::npos) << file.error();
}

TEST(MappedFileTest, EmptyFile)
{
    auto const tmpFile = TmpFile::empty();

    auto const file = MappedFile::open(tmpFile.path);
    ASSERT_TRUE(file.has_value()) << file.error();
    EXPECT_TRUE(file->bytes().empty());
}

TEST(MappedFileTest, ContentsMatch)
{
    auto const tmpFile = TmpFile::empty();
    auto const contents = "a\0b\0\0\xFF"sv;
    writeFile(tmpFile.path, contents);

    auto const file = MappedFile::open(tmpFile.path);
    ASSERT_TRUE(file.has_value()) << file.error();
    EXPECT_EQ(asString(file->bytes()), contents);
}

TEST(MappedFileTest, MovedFileKeepsMapping)
{
    auto const tmpFile = TmpFile::empty();
    auto const contents = "moved\0contents"sv;
    writeFile(tmpFile.path, contents);

    auto file = MappedFile::open(tmpFile.path);
    ASSERT_TRUE(file.has_value()) << file.error();
    auto const* const data = file->bytes().data();

    MappedFile const moved = std::move(file).value();
    EXPECT_EQ(moved.bytes().data(), data);
    EXPECT_EQ(asString(moved.bytes()), contents);
}

TEST(MappedFileTest, LargeFile)
{
    auto const tmpFile = TmpFile::empty();
    std::string contents((5 * 1024 * 1024) + 123, '\0');
    for (std::size_t i = 0; i < contents.size(); ++i)
        contents[i] = static_cast<char>((i * 31) % 251);
    writeFile(tmpFile.path, contents);

    auto const file = MappedFile::open(tmpFile.path);
    ASSERT_TRUE(file.has_value()) << file.error();
    EXPECT_EQ(file->bytes().size(), contents.size());
    EXPECT_TRUE(asString(file->bytes()) == contents);
}
