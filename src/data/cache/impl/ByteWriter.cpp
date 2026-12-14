#include "data/cache/impl/ByteWriter.hpp"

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
