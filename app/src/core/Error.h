#pragma once

#include <QString>

#include <expected>

namespace core {

/// An expected failure: an English detail for the log and, when the person should see it, a
/// translated message.
struct Error
{
    /// What went wrong, in English, for the log.
    QString detail;
    /// What the interface shows; empty to show a general message.
    QString message;
};

/// The result of an operation that may fail with an Error.
template <typename T> using Result = std::expected<T, Error>;

/// Creates the error value of a failed Result.
inline std::unexpected<Error> fail(QString detail, QString message = {})
{
    return std::unexpected(Error{.detail = std::move(detail), .message = std::move(message)});
}

} // namespace core
