#include "cluster/impl/ShellCommand.hpp"

#include <boost/algorithm/string/trim.hpp>
#include <boost/asio/buffer.hpp>
#include <boost/asio/detached.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/read.hpp>
#include <boost/asio/readable_pipe.hpp>
#include <boost/process/v2/default_launcher.hpp>
#include <boost/process/v2/process.hpp>
#include <boost/process/v2/stdio.hpp>
#include <fmt/format.h>

#include <chrono>
#include <expected>
#include <string>
#include <vector>

namespace cluster::impl {

namespace {

constexpr auto kShell = "/bin/sh";

}  // namespace

std::expected<std::string, std::string>
runShellCommand(std::string const& command, std::chrono::steady_clock::duration timeout)
{
    namespace asio = boost::asio;
    namespace process = boost::process;

    std::string out;
    std::string err;
    asio::io_context ctx;
    asio::readable_pipe stdoutPipe{ctx};
    asio::readable_pipe stderrPipe{ctx};

    boost::system::error_code startError;
    // The destructor of the process kills and reaps it if it is still running
    auto proc = process::default_process_launcher{}(
        ctx,
        startError,
        kShell,
        std::vector<std::string>{"-c", command},
        process::process_stdio{.in = nullptr, .out = stdoutPipe, .err = stderrPipe}
    );
    if (startError) {
        return std::unexpected{
            fmt::format("Failed to start shell command '{}': {}", command, startError.message())
        };
    }

    asio::async_read(stdoutPipe, asio::dynamic_buffer(out), asio::detached);
    asio::async_read(stderrPipe, asio::dynamic_buffer(err), asio::detached);

    boost::system::error_code waitError;
    int exitCode = 0;
    proc.async_wait([&](boost::system::error_code const& ec, int code) {
        waitError = ec;
        exitCode = code;
    });

    // Returns early only when the command has exited and both pipes are closed. Otherwise pending
    // reads are abandoned: a background child of the command may keep the pipes open.
    ctx.run_for(timeout);
    if (not ctx.stopped()) {
        return std::unexpected{fmt::format(
            "Shell command '{}' timed out after {} ms",
            command,
            std::chrono::duration_cast<std::chrono::milliseconds>(timeout).count()
        )};
    }

    if (waitError) {
        return std::unexpected{
            fmt::format("Failed to wait for shell command '{}': {}", command, waitError.message())
        };
    }

    if (exitCode != 0) {
        return std::unexpected{fmt::format(
            "Shell command '{}' exited with code {}: {}",
            command,
            exitCode,
            boost::algorithm::trim_copy(err)
        )};
    }

    return out;
}

}  // namespace cluster::impl
