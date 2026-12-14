#pragma once

#include <boost/iostreams/device/mapped_file.hpp>

#include <cstddef>
#include <expected>
#include <span>
#include <string>

namespace data::cache::impl {

/**
 * @brief A read-only memory map of a whole file.
 */
class MappedFile {
    boost::iostreams::mapped_file_source file_;

    explicit MappedFile(boost::iostreams::mapped_file_source const& file);

public:
    /**
     * @brief Map the whole file at the given path into memory for reading.
     *
     * An empty file is not mapped and results in empty bytes().
     *
     * @param path The path of the file to map
     * @return The mapped file; an error as a string if the file doesn't exist or can't be mapped
     */
    [[nodiscard]] static std::expected<MappedFile, std::string>
    open(std::string const& path);

    MappedFile(MappedFile const&) = delete;
    MappedFile(MappedFile&&) = default;
    MappedFile&
    operator=(MappedFile const&) = delete;
    MappedFile&
    operator=(MappedFile&&) = default;
    ~MappedFile() = default;

    /**
     * @brief Get the contents of the file.
     *
     * @return A view of the mapped memory; valid as long as this object lives
     */
    [[nodiscard]] std::span<std::byte const>
    bytes() const;
};

}  // namespace data::cache::impl
