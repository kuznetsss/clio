#include "data/cache/impl/ByteReader.hpp"

#include "util/Assert.hpp"

#include <fmt/format.h>

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace data::cache::impl {

ByteReader::ByteReader(std::span<std::byte const> data) : data_(data)
{
}

ByteReader::ByteReader(std::string_view data) : data_(std::as_bytes(std::span{data}))
{
}

std::expected<std::span<std::byte const>, std::string>
ByteReader::read(std::size_t size)
{
    if (size > remaining()) {
        return std::unexpected{fmt::format(
            "Not enough data: requested {} bytes at offset {}, but only {} remain",
            size,
            position_,
            remaining()
        )};
    }
    auto const bytes = data_.subspan(position_, size);
    position_ += size;
    return bytes;
}

std::size_t
ByteReader::remaining() const
{
    return data_.size() - position_;
}

std::size_t
ByteReader::position() const
{
    return position_;
}

std::span<std::byte const>
ByteReader::bytesSince(std::size_t startPosition) const
{
    ASSERT(
        startPosition <= position_,
        "Start position {} is past the current position {}",
        startPosition,
        position_
    );
    return data_.subspan(startPosition, position_ - startPosition);
}

}  // namespace data::cache::impl
