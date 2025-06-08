#pragma once

#include <string>
#include <nlohmann/json.hpp>

class ConfigJSON {
public:
    // Attempt to fetch and parse JSON config from a given URL
    bool fetch(const std::string& url);
    const nlohmann::json& get() const { return data_; }

private:
    nlohmann::json data_;
};
