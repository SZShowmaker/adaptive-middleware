#pragma once
#include <amw/cm/cm.hpp>
#include <map>

namespace amw::cm::someip {
struct Codec {
    std::function<std::vector<uint8_t>(const void*,size_t)> encode;
    std::function<Sample(const uint8_t*,size_t)> decode;
};
using TypeRegistry=std::map<std::string,Codec>;
struct Route {
    std::string key,type_id;
    uint16_t service{},instance{},event{},group{};
    uint8_t major{1};uint32_t minor{};
    bool publication{},reliable{};
    uint32_t cycle_ms{};
};
struct Config {
    std::string application, json, address;
    std::vector<Route> routes;
    size_t max_payload_bytes{1048576};
    uint32_t startup_timeout_ms{5000};
};
// Configuration is generated and embedded. A private temporary file is used only
// for vSomeIP's public configuration loader and removed with the binding.
std::shared_ptr<NetworkBinding> create(Config,TypeRegistry,const NetworkOptions& = {});
} // namespace amw::cm::someip
