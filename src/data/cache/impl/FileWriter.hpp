#pragma once

#include <cstddef>
#include <expected>
#include <fstream>
#include <span>
#include <string>

namespace data::cache::impl {

/**
 * @brief Writes bytes to a binary file, reporting every failure.
 */
class FileWriter {
    std::ofstream file_;
    std::string path_;

    FileWriter(std::ofstream file, std::string path);

public:
    /**
     * @brief Create or truncate the file at the given path and open it for writing.
     *
     * @param path The path of the file to write
     * @return The writer; an error as a string if the file can't be opened
     */
    [[nodiscard]] static std::expected<FileWriter, std::string>
    open(std::string const& path);

    FileWriter(FileWriter const&) = delete;
    FileWriter(FileWriter&&) = default;
    FileWriter&
    operator=(FileWriter const&) = delete;
    FileWriter&
    operator=(FileWriter&&) = default;
    ~FileWriter() = default;

    /**
     * @brief Write bytes to the file.
     *
     * @param bytes The bytes to write
     * @return An error as a string if the write failed
     */
    [[nodiscard]] std::expected<void, std::string>
    write(std::span<std::byte const> bytes);

    /**
     * @brief Flush and close the file.
     *
     * @return An error as a string if flushing or closing failed
     */
    [[nodiscard]] std::expected<void, std::string>
    close();
};

}  // namespace data::cache::impl
