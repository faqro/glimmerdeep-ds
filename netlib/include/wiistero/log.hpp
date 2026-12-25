#pragma once

#include <cstdarg>
#include <functional>
#include <string>

namespace wiistero {

enum class LogLevel { Debug, Info, Warn, Error, Off };

using LogHandler = std::function<void(LogLevel, const std::string&)>;

/// Installs a log sink (default: stderr, Warn and above). Thread-safe.
void setLogHandler(LogHandler handler);
void setLogLevel(LogLevel level);

namespace detail {
void logf(LogLevel level, const char* fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;
} // namespace detail

} // namespace wiistero

#define WLOG_DEBUG(...) ::wiistero::detail::logf(::wiistero::LogLevel::Debug, __VA_ARGS__)
#define WLOG_INFO(...) ::wiistero::detail::logf(::wiistero::LogLevel::Info, __VA_ARGS__)
#define WLOG_WARN(...) ::wiistero::detail::logf(::wiistero::LogLevel::Warn, __VA_ARGS__)
#define WLOG_ERROR(...) ::wiistero::detail::logf(::wiistero::LogLevel::Error, __VA_ARGS__)
