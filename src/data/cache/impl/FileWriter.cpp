#include "data/cache/impl/FileWriter.hpp"

#include <fmt/format.h>

#include <cstddef>
#include <expected>
#include <fstream>
#include <ios>
#include <span>
#include <string>
#include <utility>

namespace data::cache::impl {

FileWriter::FileWriter(std::ofstream file, std::string path)
    : file_(std::move(file)), path_(std::move(path))
{
}

std::expected<FileWriter, std::string>
FileWriter::open(std::string const& path)
{
    std::ofstream file(path, std::ios::binary | std::ios::out | std::ios::trunc);
    if (not file.is_open())
        return std::unexpected{fmt::format("Failed to open file '{}' for writing", path)};

    return FileWriter{std::move(file), path};
}

std::expected<void, std::string>
FileWriter::write(std::span<std::byte const> bytes)
{
    file_.write(
        reinterpret_cast<char const*>(bytes.data()), static_cast<std::streamsize>(bytes.size())
    );
    if (not file_) {
        return std::unexpected{
            fmt::format("Failed to write {} bytes to file '{}'", bytes.size(), path_)
        };
    }

    return {};
}

std::expected<void, std::string>
FileWriter::close()
{
    file_.flush();
    file_.close();
    if (not file_)
        return std::unexpected{fmt::format("Failed to flush or close file '{}'", path_)};

    return {};
}

}  // namespace data::cache::impl
