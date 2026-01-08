#pragma once
// Tiny "--key value" command line parser shared by the tools.
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "tickstore/common/status.hpp"

namespace ts {

class Args {
public:
    static Args parse(int argc, char** argv, int first = 1);

    bool has(const std::string& key) const { return values_.count(key) != 0; }
    std::string get(const std::string& key, const std::string& fallback = "") const;
    std::int64_t get_int(const std::string& key, std::int64_t fallback) const;
    Result<std::string> require(const std::string& key) const;
    std::vector<std::string> get_list(const std::string& key) const;
    const std::vector<std::string>& positional() const { return positional_; }

private:
    std::map<std::string, std::string> values_;
    std::vector<std::string> positional_;
};

std::vector<std::string> split(const std::string& text, char separator);

}  // namespace ts
