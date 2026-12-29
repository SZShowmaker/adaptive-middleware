#pragma once
#include <amw/cm/cm.hpp>
#include <map>

namespace amw::cm::someip {
struct Codec {
    std::function<std::vector<uint8_t>(const void*,size_t)> encode;
    std::function<Sample(const uint8_t*,size_t)> decode;
    std::function<std::vector<uint8_t>(const std::any&,size_t)> pack;
    std::function<std::any(const uint8_t*,size_t)> unpack;
};
using TypeRegistry=std::map<std::string,Codec>;
struct Route {
    std::string key,type_id;
    uint16_t service{},instance{},event{},group{};
    uint8_t major{1};uint32_t minor{};
    bool publication{},reliable{};
    uint32_t cycle_ms{};
    uint16_t getter{}, setter{};
};
struct Method {
    std::string key, request_type, response_type;
    uint16_t service{}, instance{}, id{};
    uint8_t major{};
    bool provider{}, reliable{};
};
struct Config {
    std::string application, json, address;
    std::vector<Route> routes;
    std::vector<Method> methods;
    size_t rpc_queue_bytes{4194304};
    size_t max_payload_bytes{1048576};
    uint32_t startup_timeout_ms{5000};
};
// Configuration is generated and embedded. A private temporary file is used only
// for vSomeIP's public configuration loader and removed with the binding.
std::shared_ptr<NetworkBinding> create(Config,TypeRegistry,const NetworkOptions& = {});
} // namespace amw::cm::someip
