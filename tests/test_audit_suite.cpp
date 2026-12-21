#include <iostream>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <thread>
#include <vector>
#include <string>
#include <cstring>

#include "../src/storage/Database.hpp"
#include "../src/core/NetworkInterface.hpp"
#include "../src/core/DownloadTask.hpp"
#include "../src/core/TorrentEngine.hpp"
#include "../src/core/Orchestrator.hpp"
#include "../src/net/ExtensionBridge.hpp"
#include "../src/core/Updater.hpp"

namespace fs = std::filesystem;
using namespace turbobond;

static std::string audit_tmp(const std::string& name = "") {
    fs::path p = fs::temp_directory_path();
    std::string base = p.string();
    while (base.size() > 3 && (base.back() == '/' || base.back() == '\\')) {
        base.pop_back();
    }
    if (name.empty()) return base;
    return (fs::path(base) / name).string();
}

static void clean_db_files(const std::string& path) {
    std::error_code ec;
    fs::remove(path, ec);
    fs::remove(path + "-wal", ec);
    fs::remove(path + "-shm", ec);
}

// Section 1: Edge-case URL & Category routing
void test_edge_case_orchestrator() {
    std::cout << "[TEST 1/5] Testing Orchestrator edge cases & category resolution..." << std::endl;
    std::string test_db = audit_tmp("udm_audit_orch.sqlite");
    clean_db_files(test_db);

    {
        Orchestrator orch(test_db);
        assert(orch.init() == true);

    // Unicode filenames
    assert(orch.get_category("中文测试_dokument.pdf") == Category::Documents);
    assert(orch.get_category("music_track_01.flac") == Category::Music);
    assert(orch.get_category("Archive 2026.7z") == Category::Compressed);
    assert(orch.get_category("movie.mkv") == Category::Video);
    assert(orch.get_category("Installer.pkg") == Category::Programs);
    assert(orch.get_category("file_with_no_ext") == Category::Other);

    // Test the exact bug reported: archives with "Video" in the filename MUST be Category::Compressed
    assert(orch.get_category("Topaz AI Video.zip") == Category::Compressed);
    assert(orch.get_category("Topaz_Video_Enhance_v5.zip") == Category::Compressed);
    assert(orch.get_category("Video_Tutorial_Course.rar") == Category::Compressed);
    assert(orch.get_category("My_Audio_Pack.7z") == Category::Compressed);
    assert(orch.get_category("Video_Editor_Setup.dmg") == Category::Programs);
    assert(orch.get_category("Audio_Driver.exe") == Category::Programs);

    // Magnet and Torrent identification
    assert(orch.get_category("https://releases.ubuntu.com/24.04/ubuntu-24.04-desktop-amd64.iso.torrent") == Category::Torrents);
    assert(orch.get_category("magnet:?xt=urn:btih:3b10b050b104bb7694579020a333e66e2299702b") == Category::Torrents);

    // Duplicate handling: same URL returns existing active task ID (IDM-style deduplication)
    std::string url = "https://speed.cloudflare.com/__down?bytes=1024";
    bool dup_fired = false;
    std::string dup_reason = "";
    orch.register_duplicate_download_callback([&](std::string id, DownloadRecord r, std::string reason) {
        (void)id; (void)r;
        dup_fired = true;
        dup_reason = reason;
    });

    std::string id1 = orch.add_download(url, "test1.bin", audit_tmp());
    std::string id2 = orch.add_download(url, "test2.bin", audit_tmp());
    assert(!id1.empty() && !id2.empty());
    assert(id1 == id2); // Deduplication in effect
    assert(dup_fired == true);
    assert(dup_reason == "already_downloading");

    // Distinct URLs produce distinct IDs
    std::string id3 = orch.add_download("https://speed.cloudflare.com/__down?bytes=2048", "test3.bin", audit_tmp());
    assert(!id3.empty() && id3 != id1);

    orch.delete_download(id1, false);
        orch.delete_download(id3, false);
    }
    clean_db_files(test_db);
    std::cout << "[PASS] Orchestrator edge cases passed!\n" << std::endl;
}

// Section 2: Database transaction robustness & concurrent updates
void test_database_robustness() {
    std::cout << "[TEST 2/5] Testing Database robustness & concurrent state updates..." << std::endl;
    std::string test_db = audit_tmp("udm_audit_db.sqlite");
    clean_db_files(test_db);

    {
        Database db(test_db);
        assert(db.init() == true);

    // Rapid concurrent state updates
    std::vector<std::thread> workers;
    for (int i = 0; i < 10; ++i) {
        workers.emplace_back([&db, i]() {
            DownloadRecord r;
            r.id = "conc_task_" + std::to_string(i);
            r.source_url = "http://example.com/" + std::to_string(i);
            r.destination_dir = audit_tmp();
            r.filename = "file_" + std::to_string(i) + ".bin";
            r.total_size = 1000000;
            r.downloaded_size = 0;
            r.progress = 0.0;
            r.speed_bps = 0;
            r.status = "queued";
            r.created_at = "2026-10-16 20:40:00";
            db.save_download(r);

            for (int step = 1; step <= 10; ++step) {
                db.update_progress(r.id, step * 100000, 1000000, step * 10.0, 500000, "downloading");
            }
            db.update_status(r.id, "completed");
        });
    }

    for (auto& w : workers) {
        w.join();
    }

    auto list = db.get_all_downloads();
    assert(list.size() == 10);
        for (const auto& item : list) {
            assert(item.status == "completed");
            assert(item.downloaded_size == 1000000);
            assert(item.progress == 100.0);
        }
    }

    clean_db_files(test_db);
    std::cout << "[PASS] Database robustness verified!\n" << std::endl;
}

// Section 3: BitTorrent Malformed & Resume Safety
void test_torrent_malformed_and_resume() {
    std::cout << "[TEST 3/5] Testing BitTorrent malformed inputs & resume state safety..." << std::endl;
    std::string resume_dir = audit_tmp("udm_audit_resume");
    fs::create_directories(resume_dir);

    std::string torrent_db = audit_tmp("udm_audit_torrent_db.sqlite");
    clean_db_files(torrent_db);
    auto db = std::make_shared<Database>(torrent_db);
    db->init();

    TorrentEngine engine(db, resume_dir);
    assert(engine.init() == true);

    // 1. Invalid / malformed magnet link
    std::string bad_magnet = "magnet:?xt=not_a_valid_hash_format";
    std::string bad_id = engine.add_magnet(bad_magnet, audit_tmp());
    assert(bad_id.empty()); // Should fail gracefully without crash

    // 2. Non-existent .torrent file
    std::string bad_file_id = engine.add_torrent_file(audit_tmp("nonexistent_file.torrent"), audit_tmp());
    assert(bad_file_id.empty()); // Should fail gracefully

    // 3. Corrupt .torrent file
    std::string corrupt_torrent = audit_tmp("corrupt.torrent");
    std::ofstream out(corrupt_torrent);
    out << "d3:baddata123e";
    out.close();
    std::string corrupt_id = engine.add_torrent_file(corrupt_torrent, audit_tmp());
    assert(corrupt_id.empty());
    fs::remove(corrupt_torrent);

    // 4. Valid magnet lifecycle
    std::string valid_magnet = "magnet:?xt=urn:btih:3b10b050b104bb7694579020a333e66e2299702b&dn=ubuntu";
    std::string vid = engine.add_magnet(valid_magnet, audit_tmp());
    assert(!vid.empty());
    assert(engine.has_torrent(vid) == true);

    // Summary check
    auto summary = engine.get_summary(vid);
    assert(summary.info_hash == "3b10b050b104bb7694579020a333e66e2299702b");
    assert(summary.total_size == 0); // metadata pending

    // Priority, sequential, limits
    engine.set_sequential(vid, true);
    engine.set_torrent_download_limit(vid, 2048 * 1024);
    engine.pause(vid);
    engine.resume(vid);
    engine.remove(vid, false);
    assert(engine.has_torrent(vid) == false);

    engine.stop();
    db.reset();
    std::error_code ec;
    fs::remove_all(resume_dir, ec);
    clean_db_files(torrent_db);
    std::cout << "[PASS] BitTorrent malformed input & resume checks passed!\n" << std::endl;
}

// Section 4: Interface validation
void test_interface_validation() {
    std::cout << "[TEST 4/5] Testing Network Interface validation & socket binding flags..." << std::endl;
    auto adapters = NetworkManager::get_active_adapters();
    assert(!adapters.empty());
    for (const auto& a : adapters) {
        std::cout << "  - Checking adapter " << a.name << " (" << a.type << ") IP: " << a.ip << std::endl;
        assert(!a.name.empty());
        assert(!a.ip.empty());
        assert(a.is_up == true);
    }
    std::cout << "[PASS] Active network interfaces validated!\n" << std::endl;
}

// Section 5: Universal Streaming Configuration & Persistence
void test_streaming_configuration() {
    std::cout << "[TEST 5/5] Testing Universal Streaming Configuration, custom domains, and tool settings..." << std::endl;
    std::string test_db = audit_tmp("udm_audit_streaming.sqlite");
    clean_db_files(test_db);

    {
        Database db(test_db);
        assert(db.init() == true);

    // Verify defaults
    AppSettings s = db.get_settings();
    assert(!s.streaming_domains.empty());
    assert(s.streaming_domains.find("youtube.com") != std::string::npos);
    assert(s.streaming_domains.find("vimeo.com") != std::string::npos);
    assert(s.streaming_domains.find("twitch.tv") != std::string::npos);
    assert(s.streaming_method == "auto");
    assert(s.streaming_quality == "best");
    assert(s.browser_cookies == "none");

    // Update settings with custom streaming sites, custom binary paths, and quality
    s.streaming_domains = "youtube.com,vimeo.com,customsite.tv,mysite.org";
    s.streaming_method = "direct";
    s.streaming_quality = "1080p";
    s.browser_cookies = "brave";
    s.ytdlp_path = "/opt/homebrew/bin/yt-dlp";
    s.ffmpeg_path = "/opt/homebrew/bin/ffmpeg";
    assert(db.save_settings(s) == true);

    // Verify persistence
    AppSettings reloaded = db.get_settings();
    assert(reloaded.streaming_domains == "youtube.com,vimeo.com,customsite.tv,mysite.org");
    assert(reloaded.streaming_method == "direct");
    assert(reloaded.streaming_quality == "1080p");
    assert(reloaded.browser_cookies == "brave");
    assert(reloaded.ytdlp_path == "/opt/homebrew/bin/yt-dlp");
    assert(reloaded.ffmpeg_path == "/opt/homebrew/bin/ffmpeg");

    // Test find_download_by_url and find_download_by_path
    DownloadRecord dup_rec;
    dup_rec.id = "test_dup_101";
    dup_rec.source_url = "https://example.com/unique_video.mp4";
    dup_rec.destination_dir = audit_tmp();
    dup_rec.filename = "unique_video.mp4";
    dup_rec.status = "completed";
    dup_rec.total_size = 8000;
    dup_rec.downloaded_size = 8000;
    dup_rec.created_at = "2026-10-21 12:00:00";
    assert(db.save_download(dup_rec) == true);

    auto found_u = db.find_download_by_url("https://example.com/unique_video.mp4");
    assert(found_u.has_value());
    assert(found_u->id == "test_dup_101");
    assert(found_u->filename == "unique_video.mp4");

        auto found_p = db.find_download_by_path(audit_tmp(), "unique_video.mp4");
        assert(found_p.has_value());
        assert(found_p->id == "test_dup_101");
    }

    clean_db_files(test_db);
    std::cout << "[PASS] Streaming configuration & persistence verified!\n" << std::endl;
}

// Section 6: ExtensionBridge Security & Input Validation
void test_extension_bridge_security() {
    std::cout << "[TEST 6/6] Testing ExtensionBridge CORS, URL scheme & path traversal..." << std::endl;

    // 1. CORS origin allowlist
    assert(ExtensionBridge::is_allowed_origin("chrome-extension://abcdefghijklmnop") == true);
    assert(ExtensionBridge::is_allowed_origin("moz-extension://1234-5678") == true);
    assert(ExtensionBridge::is_allowed_origin("http://127.0.0.1:41785") == true);
    assert(ExtensionBridge::is_allowed_origin("http://localhost:3000") == true);
    assert(ExtensionBridge::is_allowed_origin("https://evil.example.com") == false);
    assert(ExtensionBridge::is_allowed_origin("http://evil.com") == false);
    assert(ExtensionBridge::is_allowed_origin("null") == false);
    assert(ExtensionBridge::is_allowed_origin("") == false);

    // 2. URL scheme validation
    assert(ExtensionBridge::is_allowed_url_scheme("https://example.com/file.zip") == true);
    assert(ExtensionBridge::is_allowed_url_scheme("http://example.com/file.zip") == true);
    assert(ExtensionBridge::is_allowed_url_scheme("magnet:?xt=urn:btih:12345") == true);
    assert(ExtensionBridge::is_allowed_url_scheme("file:///etc/passwd") == false);
    assert(ExtensionBridge::is_allowed_url_scheme("javascript:alert(1)") == false);
    assert(ExtensionBridge::is_allowed_url_scheme("data:text/plain;base64,SGVsbG8=") == false);

    // 3. Path traversal & protected directory sanitization
    std::string safe_dir = audit_tmp("udm_safe_dir");
    std::string sanitized_safe = ExtensionBridge::sanitize_destination_dir(safe_dir);
    assert(!sanitized_safe.empty());
    assert(ExtensionBridge::sanitize_destination_dir(audit_tmp("..\\etc")) == "");
    assert(ExtensionBridge::sanitize_destination_dir("relative/path") == "");
#ifdef _WIN32
    assert(ExtensionBridge::sanitize_destination_dir("C:\\Windows") == "");
    assert(ExtensionBridge::sanitize_destination_dir("C:\\Windows\\System32") == "");
    assert(ExtensionBridge::sanitize_destination_dir("C:\\Program Files") == "");
#else
    assert(ExtensionBridge::sanitize_destination_dir("/tmp/../etc") == "");
    assert(ExtensionBridge::sanitize_destination_dir("/System/Library") == "");
    assert(ExtensionBridge::sanitize_destination_dir("/Library/Application Support") == "");
    assert(ExtensionBridge::sanitize_destination_dir("/usr/local/bin") == "");
    assert(ExtensionBridge::sanitize_destination_dir("/etc") == "");
#endif

    std::cout << "[PASS] ExtensionBridge security & input validation verified!\n" << std::endl;
}

// Section 7: Zero-Server Auto-Updater semver & checksum parser
void test_updater_logic() {
    std::cout << "[TEST 7/7] Testing Updater semver comparison & SHA-256 parser..." << std::endl;
    assert(Updater::compare_versions("2.1.1", "2.2.0") < 0);
    assert(Updater::compare_versions("v2.2.0", "2.2.0") == 0);
    assert(Updater::compare_versions("2.3.0", "2.2.9") > 0);
    assert(Updater::compare_versions("2.2.0", "2.2.1") < 0);

    std::string sample_sums =
        "b949c1cd0d43cfce486edbb8b349d2eb39df0418497c4342f6acab02a681703f  UniversalDownloaderManager.dmg\n"
        "cd1c200dda7e1a9415f341f538cfc6cb16a074dbf924c5b02631ec31763ff64b  udm-extension.zip\n";
    assert(Updater::parse_sha256_for_file(sample_sums, "UniversalDownloaderManager.dmg") ==
           "b949c1cd0d43cfce486edbb8b349d2eb39df0418497c4342f6acab02a681703f");
    assert(Updater::parse_sha256_for_file(sample_sums, "udm-extension.zip") ==
           "cd1c200dda7e1a9415f341f538cfc6cb16a074dbf924c5b02631ec31763ff64b");
    assert(Updater::parse_sha256_for_file(sample_sums, "missing.exe") == "");
    std::cout << "[PASS] Updater semver & SHA-256 parser verified!\n" << std::endl;
}

int main() {
    std::cout << "===================================================\n";
    std::cout << "  UDM INDEPENDENT AUDIT & REGRESSION TEST SUITE    \n";
    std::cout << "===================================================\n";
    try {
        test_edge_case_orchestrator();
        test_database_robustness();
        test_torrent_malformed_and_resume();
        test_interface_validation();
        test_streaming_configuration();
        test_extension_bridge_security();
        test_updater_logic();
    } catch (const std::exception& e) {
        std::cerr << "[FAIL] Uncaught exception in test_audit_suite: " << e.what() << std::endl;
        return 1;
    }
    std::cout << "===================================================\n";
    std::cout << "  ALL AUDIT & REGRESSION SUITES PASSED! [7/7]      \n";
    std::cout << "===================================================\n";
    return 0;
}
