#include "cluster/impl/Token.hpp"

#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/rand.h>
#include <xrpl/basics/strHex.h>

#include <array>
#include <expected>
#include <string>
#include <string_view>

namespace cluster::impl {

std::expected<std::string, std::string>
generateToken()
{
    std::array<unsigned char, kTokenBytes> bytes{};
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1) {
        std::array<char, 256> errorBuffer{};
        ERR_error_string_n(ERR_get_error(), errorBuffer.data(), errorBuffer.size());
        return std::unexpected{
            std::string{"Failed to generate a random token: "} + errorBuffer.data()
        };
    }

    return xrpl::strHex(bytes);
}

bool
tokensEqual(std::string_view expected, std::string_view token)
{
    if (token.empty() or token.size() != expected.size())
        return false;

    return CRYPTO_memcmp(token.data(), expected.data(), expected.size()) == 0;
}

}  // namespace cluster::impl
