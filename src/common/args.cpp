#include "tickstore/common/args.hpp"

#include <charconv>

namespace ts {

std::vector<std::string> split(const std::string& text, char separator) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (true) {
        const auto pos = text.find(separator, start);
        out.push_back(text.substr(start, pos - start));
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return out;
}

Args Args::parse(int argc, char** argv, int first) {
    Args args;
    for (int i = first; i < argc; ++i) {
        std::string token = argv[i];
        if (token.rfind("--", 0) != 0) {
            args.positional_.push_back(std::move(token));
            continue;
        }
        token.erase(0, 2);
        const auto eq = token.find('=');
        if (eq != std::string::npos) {
            args.values_[token.substr(0, eq)] = token.substr(eq + 1);
        } else if (i + 1 < argc && std::string(argv[i + 1]).rfind("--", 0) != 0) {
            args.values_[token] = argv[++i];
        } else {
            args.values_[token] = "true";
        }
    }
    return args;
}

std::string Args::get(const std::string& key, const std::string& fallback) const {
    const auto it = values_.find(key);
    return it == values_.end() ? fallback : it->second;
}

std::int64_t Args::get_int(const std::string& key, std::int64_t fallback) const {
    const auto it = values_.find(key);
    if (it == values_.end()) return fallback;
    std::int64_t out = 0;
    const auto& s = it->second;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return (ec == std::errc() && ptr == s.data() + s.size()) ? out : fallback;
}

Result<std::string> Args::require(const std::string& key) const {
    const auto it = values_.find(key);
    if (it == values_.end()) return Status::invalid("missing required flag --" + key);
    return it->second;
}

std::vector<std::string> Args::get_list(const std::string& key) const {
    const auto value = get(key);
    if (value.empty()) return {};
    return split(value, ',');
}

}  // namespace ts
