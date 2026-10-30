#pragma once

#include <string>
#include <vector>
#include <memory>
#include <mutex>
#include <optional>
#include <sqlite3.h>

namespace turbobond {

struct StreamSegment {
    int id{0};
    int64_t start_byte{0};
    int64_t end_byte{0};
    int64_t downloaded_bytes{0};
    std::string bound_interface;
    std::string status{"idle"}; // "idle", "downloading", "done", "error", "paused"
};

struct DownloadRecord {
    std::string id;
    std::string filename;
    std::string source_url;
    std::string destination_dir;
    int64_t total_size{0};
    int64_t downloaded_size{0};
    std::string status{"queued"}; // "queued", "downloading", "paused", "completed", "failed"
    double progress{0.0};
    int64_t speed_bps{0};
    std::string eta{"--:--:--"};
    std::string created_at;
    std::string error_message{""};
    std::string cookies{""};
    std::string user_agent{""};
    std::string referer{""};
};

struct AppSettings {
    std::string default_download_dir;
    int max_connections{0}; // 0 = Auto, 4, 8, 16, 32
    bool auto_suggest_folder{true};
    bool auto_retry_failed{true};
    bool auto_remove_completed{false};
    bool auto_start_downloads{false};
    std::string capture_file_types{"EXE ZIP RAR 7Z DMG ISO TAR GZ PKG BIN APK MSI PDF DOC DOCX XLS XLSX PPT PPTX TORRENT"};
    std::string streaming_domains{"youtube.com,youtu.be,googlevideo.com,vimeo.com,dailymotion.com,twitch.tv,tiktok.com,twitter.com,x.com,instagram.com,facebook.com,fb.watch,soundcloud.com,bilibili.com,rumble.com,kick.com,reddit.com,streamable.com"};
    std::string streaming_method{"auto"}; // "auto", "direct"
    std::string streaming_quality{"best"}; // "best", "1080p", "720p", "480p", "audio_only"
    std::string browser_cookies{"none"}; // "none", "brave", "chrome", "safari", "firefox"
    std::string ytdlp_path{""};
    std::string ffmpeg_path{""};
};

class Database {
public:
    explicit Database(const std::string& db_path);
    ~Database();

    bool init();
    bool save_download(const DownloadRecord& dl);
    bool update_progress(const std::string& id, int64_t downloaded, int64_t total, double progress, int64_t speed, const std::string& status);
    bool update_status(const std::string& id, const std::string& status);
    std::vector<DownloadRecord> get_all_downloads();
    std::optional<DownloadRecord> find_download_by_url(const std::string& url);
    std::optional<DownloadRecord> find_download_by_path(const std::string& dir, const std::string& filename);
    bool delete_download(const std::string& id, bool delete_file = false);
    bool update_destination(const std::string& id, const std::string& new_dir);

    bool save_segments(const std::string& download_id, const std::vector<StreamSegment>& segments);
    std::vector<StreamSegment> get_segments(const std::string& download_id);
    bool delete_segments(const std::string& download_id);

    AppSettings get_settings();
    bool save_settings(const AppSettings& settings);

private:
    std::string db_path_;
    sqlite3* db_{nullptr};
    std::mutex mutex_;
};

} // namespace turbobond
