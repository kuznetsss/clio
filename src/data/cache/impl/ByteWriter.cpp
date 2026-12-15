#include "data/cache/impl/ByteWriter.hpp"

#include "data/Types.hpp"

#include <xrpl/basics/base_uint.h>

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace data::cache::impl {

ByteWriter::ByteWriter(std::size_t reserve)
{
    buffer_.reserve(reserve);
}

void
ByteWriter::write(std::span<std::byte const> bytes)
{
    buffer_.append(reinterpret_cast<char const*>(bytes.data()), bytes.size());
}

void
ByteWriter::write(xrpl::uint256 const& value)
{
    write(std::as_bytes(std::span{value.data(), xrpl::uint256::kBytes}));
}

void
ByteWriter::write(Blob const& blob)
{
    write(std::as_bytes(std::span{blob}));
}

std::size_t
ByteWriter::size() const
{
    return buffer_.size();
}

std::string_view
ByteWriter::view() const
{
    return buffer_;
}

std::string
ByteWriter::take() &&
{
    return std::move(buffer_);
}

}  // namespace data::cache::impl
