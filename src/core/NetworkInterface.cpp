#include "NetworkInterface.hpp"

#include <ifaddrs.h>
#include <net/if.h>
#include <arpa/inet.h>
#include <cstring>
#include <iostream>

namespace turbobond {

std::vector<NetworkAdapter> NetworkManager::get_active_adapters() {
    std::vector<NetworkAdapter> adapters;
    struct ifaddrs* ifap = nullptr;

    if (getifaddrs(&ifap) != 0 || !ifap) {
        return adapters;
    }

    for (struct ifaddrs* ifa = ifap; ifa != nullptr; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) {
            continue; // only IPv4 for now
        }

        bool is_up = (ifa->ifa_flags & IFF_UP) != 0;
        bool is_running = (ifa->ifa_flags & IFF_RUNNING) != 0;
        bool is_loopback = (ifa->ifa_flags & IFF_LOOPBACK) != 0;

        if (!is_up || !is_running || is_loopback) {
            continue;
        }

        char ip_str[INET_ADDRSTRLEN];
        auto* sa = reinterpret_cast<struct sockaddr_in*>(ifa->ifa_addr);
        if (!inet_ntop(AF_INET, &(sa->sin_addr), ip_str, INET_ADDRSTRLEN)) {
            continue;
        }

        std::string name(ifa->ifa_name);
        std::string type = "other";
        if (name == "en0") {
            type = "wifi";
        } else if (name.rfind("en", 0) == 0) {
            type = "ethernet";
        }

        adapters.push_back(NetworkAdapter{
            .name = name,
            .ip = std::string(ip_str),
            .type = type,
            .is_up = is_up,
            .is_loopback = is_loopback
        });
    }

    freeifaddrs(ifap);
    return adapters;
}

} // namespace turbobond
