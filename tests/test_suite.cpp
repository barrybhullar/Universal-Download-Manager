#include <iostream>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <thread>
#include <vector>

#include "../src/storage/Database.hpp"
#include "../src/core/NetworkInterface.hpp"
#include "../src/core/TorrentEngine.hpp"
#include "../src/core/Orchestrator.hpp"

namespace fs = std::filesystem;
using namespace turbobond;

static std::string tmp_path(const std::string& name) {
    return (fs::temp_directory_path() / name).string();
}

void test_database() {
    std::cout << "[TEST] Running Database Unit Tests..." << std::endl;
    std::string test_db = tmp_path("udm_test_db.sqlite");
    if (fs::exists(test_db)) fs::remove(test_db);

    {
        Database db(test_db);
        assert(db.init() == true);

    DownloadRecord rec;
    rec.id = "test_dl_001";
    rec.source_url = "https://speed.cloudflare.com/__down?bytes=1048576";
    rec.destination_dir = fs::temp_directory_path().string();
    rec.filename = "test_1mb.bin";
    rec.total_size = 1048576;
    rec.downloaded_size = 0;
    rec.progress = 0.0;
    rec.speed_bps = 0;
    rec.status = "queued";
    rec.created_at = "2026-10-16 20:00:00";

    assert(db.save_download(rec) == true);

    auto all = db.get_all_downloads();
    assert(all.size() == 1);
    assert(all[0].id == "test_dl_001");
    assert(all[0].filename == "test_1mb.bin");
    assert(all[0].status == "queued");

    assert(db.update_progress("test_dl_001", 524288, 1048576, 50.0, 1048576, "downloading") == true);
    all = db.get_all_downloads();
    assert(all[0].downloaded_size == 524288);
    assert(all[0].status == "downloading");

    assert(db.update_status("test_dl_001", "completed") == true);
    all = db.get_all_downloads();
    assert(all[0].status == "completed");

    AppSettings s = db.get_settings();
    s.max_connections = 16;
    s.auto_suggest_folder = false;
    assert(db.save_settings(s) == true);
    AppSettings s2 = db.get_settings();
    assert(s2.max_connections == 16);
    assert(s2.auto_suggest_folder == false);

        assert(db.delete_download("test_dl_001", false) == true);
        all = db.get_all_downloads();
        assert(all.empty());
    }

    std::error_code ec;
    fs::remove(test_db, ec);
    std::cout << "[PASS] Database Unit Tests Passed!\n" << std::endl;
}

void test_network_adapters() {
    std::cout << "[TEST] Running Network Adapter Discovery Tests..." << std::endl;
    auto adapters = NetworkManager::get_active_adapters();
    std::cout << "Found " << adapters.size() << " active adapters." << std::endl;
    for (const auto& a : adapters) {
        std::cout << "  - Interface: " << a.name 
                  << " | IP: " << a.ip 
                  << " | Type: " << a.type 
                  << " | Up: " << (a.is_up ? "YES" : "NO") << std::endl;
        assert(!a.name.empty());
        assert(!a.ip.empty());
    }
    std::cout << "[PASS] Network Adapter Tests Passed!\n" << std::endl;
}

void test_torrent_engine() {
    std::cout << "[TEST] Running Torrent Engine Unit Tests..." << std::endl;
    std::string test_resume = tmp_path("udm_test_resume");
    fs::create_directories(test_resume);

    std::string torrent_db = tmp_path("udm_test_torrent_db.sqlite");
    if (fs::exists(torrent_db)) fs::remove(torrent_db);
    auto db = std::make_shared<Database>(torrent_db);
    db->init();

    TorrentEngine engine(db, test_resume);
    std::cout << "  -> Calling engine.init()..." << std::endl;
    assert(engine.init() == true);

    std::string test_magnet = "magnet:?xt=urn:btih:3b10b050b104bb7694579020a333e66e2299702b&dn=ubuntu-24.04-desktop-amd64.iso";
    std::cout << "  -> Calling engine.add_magnet()..." << std::endl;
    std::string dl_id = engine.add_magnet(test_magnet, fs::temp_directory_path().string());
    std::cout << "  -> add_magnet returned: " << dl_id << std::endl;
    assert(!dl_id.empty());
    assert(engine.has_torrent(dl_id) == true);

    std::cout << "  -> Calling engine.get_summary()..." << std::endl;
    auto summary = engine.get_summary(dl_id);
    assert(summary.id == dl_id);
    assert(summary.info_hash == "3b10b050b104bb7694579020a333e66e2299702b");

    std::cout << "  -> Calling engine.get_segments()..." << std::endl;
    auto segs = engine.get_segments(dl_id);
    assert(segs.size() == 4);

    std::cout << "  -> Calling pause/resume/remove/stop..." << std::endl;
    engine.pause(dl_id);
    engine.resume(dl_id);
    engine.set_torrent_download_limit(dl_id, 1024 * 1024);
    engine.set_sequential(dl_id, true);
    engine.remove(dl_id, false);
    assert(engine.has_torrent(dl_id) == false);

    engine.stop();
    db.reset();
    std::error_code ec;
    fs::remove_all(test_resume, ec);
    fs::remove(torrent_db, ec);
    std::cout << "[PASS] Torrent Engine Tests Passed!\n" << std::endl;
}

void test_orchestrator() {
    std::cout << "[TEST] Running Orchestrator & Routing Tests..." << std::endl;
    std::string orch_db = tmp_path("udm_test_orch.sqlite");
    if (fs::exists(orch_db)) fs::remove(orch_db);

    {
        Orchestrator orch(orch_db);
        assert(orch.init() == true);

    // Category resolution tests
    assert(orch.get_category("archive.zip") == Category::Compressed);
    assert(orch.get_category("manual.pdf") == Category::Documents);
    assert(orch.get_category("song.mp3") == Category::Music);
    assert(orch.get_category("app.dmg") == Category::Programs);
    assert(orch.get_category("movie.mp4") == Category::Video);
    assert(orch.get_category("debian.torrent") == Category::Torrents);
    assert(orch.get_category("magnet:?xt=urn:btih:abc") == Category::Torrents);

    // Magnet addition via Orchestrator
    std::string magnet = "magnet:?xt=urn:btih:3b10b050b104bb7694579020a333e66e2299702b&dn=test";
    std::string tid = orch.add_download(magnet, "", fs::temp_directory_path().string());
    assert(!tid.empty());
    assert(orch.is_torrent(tid) == true);

    orch.pause_download(tid);
    orch.resume_download(tid);
        orch.delete_download(tid, false);
    }

    std::error_code ec;
    fs::remove(orch_db, ec);
    std::cout << "[PASS] Orchestrator Tests Passed!\n" << std::endl;
}

int main() {
    std::cout << "========================================\n";
    std::cout << " UNIVERSAL DOWNLOAD MANAGER TEST SUITE  \n";
    std::cout << "========================================\n";

    try {
        test_database();
        test_network_adapters();
        test_torrent_engine();
        test_orchestrator();
    } catch (const std::exception& e) {
        std::cerr << "[FAIL] Uncaught exception in test_suite: " << e.what() << std::endl;
        return 1;
    }

    std::cout << "========================================\n";
    std::cout << " ALL UNIT & INTEGRATION TESTS PASSED!   \n";
    std::cout << "========================================\n";
    return 0;
}
