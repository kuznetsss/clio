#include "data/cache/impl/MappedFile.hpp"

#include <boost/iostreams/device/mapped_file.hpp>
#include <fmt/format.h>

#include <cstddef>
#include <exception>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <system_error>

namespace data::cache::impl {

MappedFile::MappedFile(boost::iostreams::mapped_file_source const& file) : file_(file)
{
}

std::expected<MappedFile, std::string>
MappedFile::open(std::string const& path)
{
    std::error_code ec;
    auto const size = std::filesystem::file_size(path, ec);
    if (ec) {
        return std::unexpected{
            fmt::format("Failed to get size of file '{}': {}", path, ec.message())
        };
    }

    // Mapping 0 bytes fails, so an empty file is left unmapped
    if (size == 0)
        return MappedFile{boost::iostreams::mapped_file_source{}};

    try {
        return MappedFile{boost::iostreams::mapped_file_source{path}};
    } catch (std::exception const& e) {
        return std::unexpected{fmt::format("Failed to map file '{}': {}", path, e.what())};
    }
}

std::span<std::byte const>
MappedFile::bytes() const
{
    if (not file_.is_open())
        return {};

    return std::as_bytes(std::span{file_.data(), file_.size()});
}

}  // namespace data::cache::impl
