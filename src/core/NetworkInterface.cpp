#include "NetworkInterface.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")
#else
#include <ifaddrs.h>
#include <net/if.h>
#include <arpa/inet.h>
#endif
#include <cctype>
#include <cstring>
#include <iostream>

namespace turbobond {

std::vector<NetworkAdapter> NetworkManager::get_active_adapters() {
    std::vector<NetworkAdapter> adapters;

#ifdef _WIN32
    ULONG buf_len = 15000;
    std::vector<BYTE> buffer(buf_len);
    PIP_ADAPTER_ADDRESSES addresses = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
    ULONG ret = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr, addresses, &buf_len);
    if (ret == ERROR_BUFFER_OVERFLOW) {
        buffer.resize(buf_len);
        addresses = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
        ret = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr, addresses, &buf_len);
    }
    if (ret != NO_ERROR) {
        return adapters;
    }

    for (PIP_ADAPTER_ADDRESSES curr = addresses; curr != nullptr; curr = curr->Next) {
        if (curr->OperStatus != IfOperStatusUp) continue;
        if (curr->IfType != IF_TYPE_ETHERNET_CSMACD && curr->IfType != IF_TYPE_IEEE80211) continue;

        for (PIP_ADAPTER_UNICAST_ADDRESS ua = curr->FirstUnicastAddress; ua != nullptr; ua = ua->Next) {
            if (!ua->Address.lpSockaddr || ua->Address.lpSockaddr->sa_family != AF_INET) continue;
            char ip_str[INET_ADDRSTRLEN] = {0};
            auto* sa = reinterpret_cast<struct sockaddr_in*>(ua->Address.lpSockaddr);
            if (!inet_ntop(AF_INET, &(sa->sin_addr), ip_str, INET_ADDRSTRLEN)) continue;

            std::string ip(ip_str);
            if (ip.rfind("169.254.", 0) == 0 || ip.rfind("127.", 0) == 0 || ip == "0.0.0.0") continue;

            std::string type = (curr->IfType == IF_TYPE_IEEE80211) ? "wifi" : "ethernet";
            // On Windows, libcurl CURLOPT_INTERFACE accepts the local IPv4 address directly
            adapters.push_back(NetworkAdapter{
                .name = ip,
                .ip = ip,
                .type = type,
                .is_up = true,
                .is_loopback = false
            });
            break;
        }
    }
    return adapters;
#else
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
        // Rule 5: Only bind to physical interfaces (en0, en1, en7, etc.)
        // Strictly filter out virtual/tunnel interfaces (lo*, utun*, awdl*, llw*, bridge*, ap*)
        if (name.rfind("en", 0) != 0) {
            continue;
        }
        // Verify interface name is en followed strictly by digits
        bool all_digits = true;
        for (size_t i = 2; i < name.length(); ++i) {
            if (!std::isdigit(static_cast<unsigned char>(name[i]))) {
                all_digits = false;
                break;
            }
        }
        if (!all_digits || name.length() <= 2) {
            continue;
        }

        std::string ip(ip_str);
        // Strictly filter out link-local IPs (169.254.*) and loopback/invalid IPs
        if (ip.rfind("169.254.", 0) == 0 || ip.rfind("127.", 0) == 0 || ip == "0.0.0.0") {
            continue;
        }

        std::string type = (name == "en0") ? "wifi" : "ethernet";

        adapters.push_back(NetworkAdapter{
            .name = name,
            .ip = ip,
            .type = type,
            .is_up = is_up,
            .is_loopback = is_loopback
        });
    }

    freeifaddrs(ifap);
    return adapters;
#endif
}

} // namespace turbobond
