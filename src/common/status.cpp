#include "tickstore/common/status.hpp"

namespace ts {

std::string_view to_string(StatusCode code) {
    switch (code) {
        case StatusCode::kOk: return "OK";
        case StatusCode::kInvalidArgument: return "INVALID_ARGUMENT";
        case StatusCode::kNotFound: return "NOT_FOUND";
        case StatusCode::kIoError: return "IO_ERROR";
        case StatusCode::kCorruption: return "CORRUPTION";
        case StatusCode::kUnsupported: return "UNSUPPORTED";
        case StatusCode::kFailedPrecondition: return "FAILED_PRECONDITION";
        case StatusCode::kUnavailable: return "UNAVAILABLE";
    }
    return "UNKNOWN";
}

std::string Status::to_string() const {
    std::string out(ts::to_string(code_));
    if (!message_.empty()) {
        out += ": ";
        out += message_;
    }
    return out;
}

}  // namespace ts
