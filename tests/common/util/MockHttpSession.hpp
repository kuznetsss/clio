#pragma once

#include <boost/beast/http/message.hpp>
#include <boost/beast/http/string_body.hpp>
#include <gmock/gmock.h>

/**
 * @brief A mock of the part of a legacy HTTP session that sends complete responses.
 */
struct MockHttpSessionBase {
    MOCK_METHOD(
        void,
        sendHttpResponse,
        (boost::beast::http::response<boost::beast::http::string_body> response),
        ()
    );
};

using MockHttpSession = testing::StrictMock<MockHttpSessionBase>;
using NiceMockHttpSession = testing::NiceMock<MockHttpSessionBase>;
