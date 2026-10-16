#pragma once

#include <string>
#include <vector>

namespace turbobond {

struct NetworkAdapter {
    std::string name;       // e.g. "en7", "en0"
    std::string ip;         // e.g. "192.168.1.14"
    std::string type;       // "ethernet", "wifi", "other"
    bool is_up{false};
    bool is_loopback{false};
};

class NetworkManager {
public:
    static std::vector<NetworkAdapter> get_active_adapters();
};

} // namespace turbobond
