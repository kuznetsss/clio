#include "data/cache/impl/ByteReader.hpp"

#include "data/cache/impl/LittleEndian.hpp"
#include "util/Assert.hpp"

#include <fmt/format.h>
#include <xrpl/basics/base_uint.h>

#include <cstddef>
#include <cstdint>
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
ByteReader::readBytes(std::size_t size)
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

template <>
std::expected<std::uint32_t, std::string>
ByteReader::read<std::uint32_t>()
{
    return readBytes(sizeof(std::uint32_t)).transform([](std::span<std::byte const> bytes) {
        return fromLittleEndian<std::uint32_t>(bytes.first<sizeof(std::uint32_t)>());
    });
}

template <>
std::expected<xrpl::uint256, std::string>
ByteReader::read<xrpl::uint256>()
{
    return readBytes(xrpl::uint256::kBytes).transform([](std::span<std::byte const> bytes) {
        return xrpl::uint256::fromVoid(bytes.data());
    });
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
