#pragma once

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

private:
    void server_loop();
    void handle_client(int client_fd);

    std::shared_ptr<Orchestrator> orchestrator_;
    int port_;
    int server_fd_{-1};
    std::atomic<bool> is_running_{false};
    std::thread server_thread_;
};

} // namespace turbobond
