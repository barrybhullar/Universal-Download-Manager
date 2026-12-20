#include "Database.hpp"
#include <iostream>
#include <chrono>
#include <filesystem>
#ifndef _WIN32
#include <pwd.h>
#include <unistd.h>
#endif

namespace turbobond {

static inline std::string safe_text(sqlite3_stmt* stmt, int col) {
    const unsigned char* txt = sqlite3_column_text(stmt, col);
    return txt ? reinterpret_cast<const char*>(txt) : "";
}

static std::string get_default_download_path() {
#ifdef _WIN32
    const char* home = getenv("USERPROFILE");
    if (home) {
        return std::string(home) + "\\Downloads\\UDM Downloads";
    }
    return "C:\\Users\\Public\\Downloads\\UDM Downloads";
#else
    const char* home = getenv("HOME");
    if (!home) {
        struct passwd* pw = getpwuid(getuid());
        if (pw) home = pw->pw_dir;
    }
    if (home) {
        return std::string(home) + "/Downloads/UDM Downloads";
    }
    return "/tmp/UDM Downloads";
#endif
}

Database::Database(const std::string& db_path) : db_path_(db_path) {}

Database::~Database() {
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

bool Database::init() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (sqlite3_open_v2(db_path_.c_str(), &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr) != SQLITE_OK) {
        std::cerr << "[DB ERROR] Failed to open SQLite database: " << (db_ ? sqlite3_errmsg(db_) : "out of memory") << std::endl;
        return false;
    }

    // Enable WAL mode for high performance, fallback to DELETE if WAL is unsupported
    char* err_msg = nullptr;
    if (sqlite3_exec(db_, "PRAGMA journal_mode=WAL;", nullptr, nullptr, &err_msg) != SQLITE_OK) {
        if (err_msg) sqlite3_free(err_msg);
        err_msg = nullptr;
        sqlite3_exec(db_, "PRAGMA journal_mode=DELETE;", nullptr, nullptr, nullptr);
    }
    sqlite3_exec(db_, "PRAGMA synchronous=NORMAL;", nullptr, nullptr, nullptr);

    const char* schema = R"(
        CREATE TABLE IF NOT EXISTS downloads (
            id TEXT PRIMARY KEY,
            filename TEXT NOT NULL,
            source_url TEXT NOT NULL,
            destination_dir TEXT NOT NULL,
            total_size INTEGER DEFAULT 0,
            downloaded_size INTEGER DEFAULT 0,
            status TEXT NOT NULL,
            progress REAL DEFAULT 0.0,
            speed_bps INTEGER DEFAULT 0,
            created_at TEXT NOT NULL
        );

        CREATE TABLE IF NOT EXISTS download_segments (
            download_id TEXT NOT NULL,
            segment_id INTEGER NOT NULL,
            start_byte INTEGER NOT NULL,
            end_byte INTEGER NOT NULL,
            downloaded_bytes INTEGER NOT NULL,
            bound_interface TEXT,
            status TEXT NOT NULL,
            PRIMARY KEY (download_id, segment_id)
        );

        CREATE TABLE IF NOT EXISTS settings (
            key TEXT PRIMARY KEY,
            value TEXT NOT NULL
        );
    )";

    if (sqlite3_exec(db_, schema, nullptr, nullptr, &err_msg) != SQLITE_OK) {
        std::cerr << "[DB ERROR] Failed to create schema: " << (err_msg ? err_msg : "unknown") << std::endl;
        if (err_msg) sqlite3_free(err_msg);
        return false;
    }

    // Auto-migrate schema: ensure columns exist for credentials & error persistence
    sqlite3_exec(db_, "ALTER TABLE downloads ADD COLUMN cookies TEXT DEFAULT '';", nullptr, nullptr, nullptr);
    sqlite3_exec(db_, "ALTER TABLE downloads ADD COLUMN user_agent TEXT DEFAULT '';", nullptr, nullptr, nullptr);
    sqlite3_exec(db_, "ALTER TABLE downloads ADD COLUMN referer TEXT DEFAULT '';", nullptr, nullptr, nullptr);
    sqlite3_exec(db_, "ALTER TABLE downloads ADD COLUMN error_message TEXT DEFAULT '';", nullptr, nullptr, nullptr);

    return true;
}

bool Database::save_download(const DownloadRecord& dl) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;

    const char* sql = R"(
        INSERT OR REPLACE INTO downloads 
        (id, filename, source_url, destination_dir, total_size, downloaded_size, status, progress, speed_bps, created_at, cookies, user_agent, referer, error_message)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);
    )";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }

    sqlite3_bind_text(stmt, 1, dl.id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, dl.filename.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, dl.source_url.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, dl.destination_dir.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 5, dl.total_size);
    sqlite3_bind_int64(stmt, 6, dl.downloaded_size);
    sqlite3_bind_text(stmt, 7, dl.status.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 8, dl.progress);
    sqlite3_bind_int64(stmt, 9, dl.speed_bps);
    sqlite3_bind_text(stmt, 10, dl.created_at.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 11, dl.cookies.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 12, dl.user_agent.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 13, dl.referer.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 14, dl.error_message.c_str(), -1, SQLITE_TRANSIENT);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

bool Database::update_progress(const std::string& id, int64_t downloaded, int64_t total, double progress, int64_t speed, const std::string& status) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;

    const char* sql = R"(
        UPDATE downloads 
        SET downloaded_size = ?, total_size = ?, progress = ?, speed_bps = ?, status = ?
        WHERE id = ?;
    )";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }

    sqlite3_bind_int64(stmt, 1, downloaded);
    sqlite3_bind_int64(stmt, 2, total);
    sqlite3_bind_double(stmt, 3, progress);
    sqlite3_bind_int64(stmt, 4, speed);
    sqlite3_bind_text(stmt, 5, status.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 6, id.c_str(), -1, SQLITE_TRANSIENT);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

bool Database::update_status(const std::string& id, const std::string& status) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;

    const char* sql = "UPDATE downloads SET status = ? WHERE id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }

    sqlite3_bind_text(stmt, 1, status.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, id.c_str(), -1, SQLITE_TRANSIENT);

    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

std::vector<DownloadRecord> Database::get_all_downloads() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<DownloadRecord> list;
    if (!db_) return list;

    const char* sql = "SELECT id, filename, source_url, destination_dir, total_size, downloaded_size, status, progress, speed_bps, created_at, cookies, user_agent, referer, error_message FROM downloads ORDER BY rowid DESC;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return list;
    }

    auto safe_text = [](sqlite3_stmt* s, int col) -> std::string {
        const unsigned char* t = sqlite3_column_text(s, col);
        return t ? reinterpret_cast<const char*>(t) : "";
    };

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        DownloadRecord dl;
        dl.id = safe_text(stmt, 0);
        dl.filename = safe_text(stmt, 1);
        dl.source_url = safe_text(stmt, 2);
        dl.destination_dir = safe_text(stmt, 3);
        dl.total_size = sqlite3_column_int64(stmt, 4);
        dl.downloaded_size = sqlite3_column_int64(stmt, 5);
        dl.status = safe_text(stmt, 6);
        dl.progress = sqlite3_column_double(stmt, 7);
        dl.speed_bps = sqlite3_column_int64(stmt, 8);
        dl.created_at = safe_text(stmt, 9);
        dl.cookies = safe_text(stmt, 10);
        dl.user_agent = safe_text(stmt, 11);
        dl.referer = safe_text(stmt, 12);
        dl.error_message = safe_text(stmt, 13);
        if (dl.status == "completed") {
            dl.eta = "00:00:00";
        } else if (dl.speed_bps > 0 && dl.total_size > dl.downloaded_size) {
            int64_t rem = dl.total_size - dl.downloaded_size;
            int64_t secs = rem / dl.speed_bps;
            int h = static_cast<int>(secs / 3600);
            int m = static_cast<int>((secs % 3600) / 60);
            int s = static_cast<int>(secs % 60);
            char buf[32];
            snprintf(buf, sizeof(buf), "%02d:%02d:%02d", h, m, s);
            dl.eta = buf;
        } else {
            dl.eta = "--:--:--";
        }
        list.push_back(dl);
    }

    sqlite3_finalize(stmt);
    return list;
}

std::optional<DownloadRecord> Database::find_download_by_url(const std::string& url) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_ || url.empty()) return std::nullopt;

    const char* sql = "SELECT id, filename, source_url, destination_dir, total_size, downloaded_size, status, progress, speed_bps, created_at, cookies, user_agent, referer, error_message FROM downloads WHERE source_url = ? ORDER BY id DESC LIMIT 1;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return std::nullopt;
    }

    auto safe_text = [](sqlite3_stmt* s, int col) -> std::string {
        const unsigned char* t = sqlite3_column_text(s, col);
        return t ? reinterpret_cast<const char*>(t) : "";
    };

    sqlite3_bind_text(stmt, 1, url.c_str(), -1, SQLITE_TRANSIENT);
    std::optional<DownloadRecord> res = std::nullopt;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        DownloadRecord dl;
        dl.id = safe_text(stmt, 0);
        dl.filename = safe_text(stmt, 1);
        dl.source_url = safe_text(stmt, 2);
        dl.destination_dir = safe_text(stmt, 3);
        dl.total_size = sqlite3_column_int64(stmt, 4);
        dl.downloaded_size = sqlite3_column_int64(stmt, 5);
        dl.status = safe_text(stmt, 6);
        dl.progress = sqlite3_column_double(stmt, 7);
        dl.speed_bps = sqlite3_column_int64(stmt, 8);
        dl.created_at = safe_text(stmt, 9);
        dl.cookies = safe_text(stmt, 10);
        dl.user_agent = safe_text(stmt, 11);
        dl.referer = safe_text(stmt, 12);
        dl.error_message = safe_text(stmt, 13);
        dl.eta = "--:--:--";
        res = dl;
    }
    sqlite3_finalize(stmt);
    return res;
}

std::optional<DownloadRecord> Database::find_download_by_path(const std::string& dir, const std::string& filename) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_ || dir.empty() || filename.empty()) return std::nullopt;

    const char* sql = "SELECT id, filename, source_url, destination_dir, total_size, downloaded_size, status, progress, speed_bps, created_at FROM downloads WHERE destination_dir = ? AND filename = ? ORDER BY id DESC LIMIT 1;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return std::nullopt;
    }

    auto safe_text = [](sqlite3_stmt* s, int col) -> std::string {
        const unsigned char* t = sqlite3_column_text(s, col);
        return t ? reinterpret_cast<const char*>(t) : "";
    };

    sqlite3_bind_text(stmt, 1, dir.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, filename.c_str(), -1, SQLITE_TRANSIENT);
    std::optional<DownloadRecord> res = std::nullopt;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        DownloadRecord dl;
        dl.id = safe_text(stmt, 0);
        dl.filename = safe_text(stmt, 1);
        dl.source_url = safe_text(stmt, 2);
        dl.destination_dir = safe_text(stmt, 3);
        dl.total_size = sqlite3_column_int64(stmt, 4);
        dl.downloaded_size = sqlite3_column_int64(stmt, 5);
        dl.status = safe_text(stmt, 6);
        dl.progress = sqlite3_column_double(stmt, 7);
        dl.speed_bps = sqlite3_column_int64(stmt, 8);
        dl.created_at = safe_text(stmt, 9);
        dl.eta = "--:--:--";
        res = dl;
    }
    sqlite3_finalize(stmt);
    return res;
}

bool Database::delete_download(const std::string& id, bool delete_file) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;

    if (delete_file) {
        // Query destination path
        const char* q_sql = "SELECT destination_dir, filename FROM downloads WHERE id = ?;";
        sqlite3_stmt* q_stmt = nullptr;
        if (sqlite3_prepare_v2(db_, q_sql, -1, &q_stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(q_stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(q_stmt) == SQLITE_ROW) {
                std::string dir = safe_text(q_stmt, 0);
                std::string fname = safe_text(q_stmt, 1);
                std::string full_path = dir + "/" + fname;
                std::error_code ec;
                std::filesystem::remove(full_path, ec);
            }
            sqlite3_finalize(q_stmt);
        }
    }

    const char* sql = "DELETE FROM downloads WHERE id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }

    sqlite3_bind_text(stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);

    const char* seg_sql = "DELETE FROM download_segments WHERE download_id = ?;";
    sqlite3_stmt* seg_stmt = nullptr;
    if (sqlite3_prepare_v2(db_, seg_sql, -1, &seg_stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(seg_stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(seg_stmt);
        sqlite3_finalize(seg_stmt);
    }

    return ok;
}

bool Database::update_destination(const std::string& id, const std::string& new_dir) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;

    const char* sql = "UPDATE downloads SET destination_dir = ? WHERE id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }

    sqlite3_bind_text(stmt, 1, new_dir.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, id.c_str(), -1, SQLITE_TRANSIENT);
    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

AppSettings Database::get_settings() {
    std::lock_guard<std::mutex> lock(mutex_);
    AppSettings s;
    s.default_download_dir = get_default_download_path();

    if (!db_) return s;

    const char* sql = "SELECT key, value FROM settings;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return s;
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        std::string k = safe_text(stmt, 0);
        std::string v = safe_text(stmt, 1);
        if (k == "default_download_dir" && !v.empty()) {
            const char* home = getenv("HOME");
            if (home && (v == std::string(home) + "/Downloads" || v == std::string(home) + "/Downloads/")) {
                s.default_download_dir = std::string(home) + "/Downloads/UDM Downloads";
            } else {
                s.default_download_dir = v;
            }
        }
        else if (k == "max_connections") {
            try {
                int mc = std::stoi(v);
                if (mc > 0 && mc <= 64) s.max_connections = mc;
            } catch (...) {
                s.max_connections = 8;
            }
        }
        else if (k == "auto_suggest_folder") s.auto_suggest_folder = (v == "1");
        else if (k == "auto_retry_failed") s.auto_retry_failed = (v == "1");
        else if (k == "auto_remove_completed") s.auto_remove_completed = (v == "1");
        else if (k == "auto_start_downloads") s.auto_start_downloads = (v == "1");
        else if (k == "capture_file_types" && !v.empty()) s.capture_file_types = v;
        else if (k == "streaming_domains" && !v.empty()) s.streaming_domains = v;
        else if (k == "streaming_method" && !v.empty()) s.streaming_method = v;
        else if (k == "streaming_quality" && !v.empty()) s.streaming_quality = v;
        else if (k == "browser_cookies") s.browser_cookies = v;
        else if (k == "ytdlp_path") s.ytdlp_path = v;
        else if (k == "ffmpeg_path") s.ffmpeg_path = v;
    }

    sqlite3_finalize(stmt);
    return s;
}

bool Database::save_settings(const AppSettings& settings) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;

    auto set_val = [this](const std::string& k, const std::string& v) {
        const char* sql = "INSERT OR REPLACE INTO settings (key, value) VALUES (?, ?);";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, k.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, v.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }
    };

    set_val("default_download_dir", settings.default_download_dir);
    set_val("max_connections", std::to_string(settings.max_connections));
    set_val("auto_suggest_folder", settings.auto_suggest_folder ? "1" : "0");
    set_val("auto_retry_failed", settings.auto_retry_failed ? "1" : "0");
    set_val("auto_remove_completed", settings.auto_remove_completed ? "1" : "0");
    set_val("auto_start_downloads", settings.auto_start_downloads ? "1" : "0");
    set_val("capture_file_types", settings.capture_file_types);
    set_val("streaming_domains", settings.streaming_domains);
    set_val("streaming_method", settings.streaming_method);
    set_val("streaming_quality", settings.streaming_quality);
    set_val("browser_cookies", settings.browser_cookies);
    set_val("ytdlp_path", settings.ytdlp_path);
    set_val("ffmpeg_path", settings.ffmpeg_path);

    return true;
}

bool Database::save_segments(const std::string& download_id, const std::vector<StreamSegment>& segments) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_ || segments.empty()) return false;

    const char* sql = R"(
        INSERT OR REPLACE INTO download_segments
        (download_id, segment_id, start_byte, end_byte, downloaded_bytes, bound_interface, status)
        VALUES (?, ?, ?, ?, ?, ?, ?);
    )";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }

    // Wrap in a single transaction so 70+ segments write in 1 single fast disk write
    sqlite3_exec(db_, "BEGIN IMMEDIATE TRANSACTION;", nullptr, nullptr, nullptr);

    for (const auto& seg : segments) {
        sqlite3_reset(stmt);
        sqlite3_bind_text(stmt, 1, download_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 2, seg.id);
        sqlite3_bind_int64(stmt, 3, seg.start_byte);
        sqlite3_bind_int64(stmt, 4, seg.end_byte);
        sqlite3_bind_int64(stmt, 5, seg.downloaded_bytes);
        sqlite3_bind_text(stmt, 6, seg.bound_interface.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 7, seg.status.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
    }

    sqlite3_finalize(stmt);
    sqlite3_exec(db_, "COMMIT TRANSACTION;", nullptr, nullptr, nullptr);
    return true;
}

std::vector<StreamSegment> Database::get_segments(const std::string& download_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<StreamSegment> segs;
    if (!db_) return segs;

    const char* sql = "SELECT segment_id, start_byte, end_byte, downloaded_bytes, bound_interface, status FROM download_segments WHERE download_id = ? ORDER BY segment_id ASC;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return segs;
    }

    sqlite3_bind_text(stmt, 1, download_id.c_str(), -1, SQLITE_TRANSIENT);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        StreamSegment s;
        s.id = sqlite3_column_int(stmt, 0);
        s.start_byte = sqlite3_column_int64(stmt, 1);
        s.end_byte = sqlite3_column_int64(stmt, 2);
        s.downloaded_bytes = sqlite3_column_int64(stmt, 3);
        s.bound_interface = safe_text(stmt, 4);
        s.status = safe_text(stmt, 5);
        segs.push_back(s);
    }

    sqlite3_finalize(stmt);
    return segs;
}

bool Database::delete_segments(const std::string& download_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;

    const char* sql = "DELETE FROM download_segments WHERE download_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }

    sqlite3_bind_text(stmt, 1, download_id.c_str(), -1, SQLITE_TRANSIENT);
    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

} // namespace turbobond
