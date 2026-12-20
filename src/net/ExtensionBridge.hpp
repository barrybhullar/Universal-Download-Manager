#pragma once

#include <cstdint>
#include <string>
#include <memory>
#include <thread>
#include <atomic>
#include "../core/Orchestrator.hpp"

namespace turbobond {

class ExtensionBridge {
public:
    ExtensionBridge(std::shared_ptr<Orchestrator> orchestrator, int port = 41785);
    ~ExtensionBridge();

    bool start();
    void stop();

    // Security & input validation helpers (exposed for unit testing)
    static bool is_allowed_origin(const std::string& origin);
    static bool is_allowed_url_scheme(const std::string& url);
    static std::string sanitize_destination_dir(const std::string& raw_dir);

private:
    void server_loop();
    void handle_client(intptr_t client_fd);

    std::shared_ptr<Orchestrator> orchestrator_;
    int port_;
    intptr_t server_fd_{-1};
    std::atomic<bool> is_running_{false};
    std::thread server_thread_;
};

} // namespace turbobond
