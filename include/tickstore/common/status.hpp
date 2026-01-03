#pragma once
// Error handling without exceptions on the data path: Status and Result<T>.
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace ts {

enum class StatusCode {
    kOk,
    kInvalidArgument,
    kNotFound,
    kIoError,
    kCorruption,
    kUnsupported,
    kFailedPrecondition,
    kUnavailable,
};

std::string_view to_string(StatusCode code);

class [[nodiscard]] Status {
public:
    Status() = default;
    Status(StatusCode code, std::string message) : code_(code), message_(std::move(message)) {}

    static Status ok() { return {}; }
    static Status invalid(std::string m) { return {StatusCode::kInvalidArgument, std::move(m)}; }
    static Status not_found(std::string m) { return {StatusCode::kNotFound, std::move(m)}; }
    static Status io(std::string m) { return {StatusCode::kIoError, std::move(m)}; }
    static Status corruption(std::string m) { return {StatusCode::kCorruption, std::move(m)}; }
    static Status unsupported(std::string m) { return {StatusCode::kUnsupported, std::move(m)}; }
    static Status precondition(std::string m) {
        return {StatusCode::kFailedPrecondition, std::move(m)};
    }
    static Status unavailable(std::string m) { return {StatusCode::kUnavailable, std::move(m)}; }

    bool is_ok() const { return code_ == StatusCode::kOk; }
    StatusCode code() const { return code_; }
    const std::string& message() const { return message_; }
    std::string to_string() const;

private:
    StatusCode code_ = StatusCode::kOk;
    std::string message_;
};

// Holds either a value or a non-OK Status.
template <typename T>
class [[nodiscard]] Result {
public:
    Result(T value) : data_(std::in_place_index<0>, std::move(value)) {}
    Result(Status status) : data_(std::in_place_index<1>, std::move(status)) {}

    bool is_ok() const { return data_.index() == 0; }
    Status status() const { return is_ok() ? Status::ok() : std::get<1>(data_); }
    T& value() & { return std::get<0>(data_); }
    const T& value() const& { return std::get<0>(data_); }
    T&& value() && { return std::get<0>(std::move(data_)); }

private:
    std::variant<T, Status> data_;
};

#define TS_CONCAT_INNER(a, b) a##b
#define TS_CONCAT(a, b) TS_CONCAT_INNER(a, b)

#define TS_RETURN_IF_ERROR(expr)                       \
    do {                                               \
        ::ts::Status ts_status_ = (expr);              \
        if (!ts_status_.is_ok()) return ts_status_;    \
    } while (false)

#define TS_ASSIGN_OR_RETURN_IMPL(tmp, lhs, expr) \
    auto tmp = (expr);                           \
    if (!tmp.is_ok()) return tmp.status();       \
    lhs = std::move(tmp).value()

#define TS_ASSIGN_OR_RETURN(lhs, expr) \
    TS_ASSIGN_OR_RETURN_IMPL(TS_CONCAT(ts_result_, __LINE__), lhs, expr)

}  // namespace ts
