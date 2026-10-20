#include <iostream>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <thread>
#include <vector>

#include "../src/storage/Database.hpp"
#include "../src/core/NetworkInterface.hpp"
#include "../src/core/DownloadTask.hpp"
#include "../src/core/Orchestrator.hpp"

namespace fs = std::filesystem;
using namespace turbobond;

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <url> [dest_file]" << std::endl;
        return 1;
    }

    std::string url = argv[1];
    std::string dest_path = (argc >= 3) ? argv[2] : "/tmp/udm_download_test.bin";
    if (fs::exists(dest_path)) fs::remove(dest_path);

    std::cout << "[TEST] Starting DownloadTask Bonding Test for URL: " << url << std::endl;
    auto adapters = NetworkManager::get_active_adapters();
    std::cout << "[TEST] Available Adapters: " << adapters.size() << std::endl;
    for (const auto& a : adapters) {
        std::cout << "  - " << a.name << " (" << a.type << ") IP: " << a.ip << std::endl;
    }

    std::string test_db = "/tmp/udm_bonding_task_db.sqlite";
    if (fs::exists(test_db)) fs::remove(test_db);
    auto db = std::make_shared<Database>(test_db);
    db->init();

    DownloadRecord rec;
    rec.id = "test_e2e_01";
    rec.source_url = url;
    rec.destination_dir = fs::path(dest_path).parent_path().string();
    rec.filename = fs::path(dest_path).filename().string();
    rec.total_size = 0;
    rec.downloaded_size = 0;
    rec.progress = 0.0;
    rec.speed_bps = 0;
    rec.status = "queued";

    auto task = std::make_shared<DownloadTask>(rec, db, adapters);
    
    std::atomic<bool> finished{false};
    std::atomic<bool> success{false};

    task->start([&](const DownloadRecord& r, const std::vector<StreamSegment>& segs) {
        std::cout << "\r[PROGRESS] " << r.progress << "% | Speed: " 
                  << (r.speed_bps / 1024.0 / 1024.0) << " MB/s | Status: " << r.status
                  << " | Segments: " << segs.size() << std::flush;

        if (r.status == "completed") {
            success = true;
            finished = true;
        } else if (r.status == "failed" || r.status == "error") {
            success = false;
            finished = true;
        }
    });

    int timeout_sec = 60;
    while (!finished && timeout_sec-- > 0) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    std::cout << std::endl;

    if (!finished) {
        std::cerr << "[FAIL] Download timed out!" << std::endl;
        task->cancel();
        return 2;
    }

    if (!success) {
        std::cerr << "[FAIL] Download reported failure!" << std::endl;
        return 3;
    }

    if (!fs::exists(dest_path)) {
        std::cerr << "[FAIL] Destination file does not exist!" << std::endl;
        return 4;
    }

    size_t sz = fs::file_size(dest_path);
    std::cout << "[PASS] Download completed successfully! File size: " << sz << " bytes." << std::endl;
    return 0;
}
