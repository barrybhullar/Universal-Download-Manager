#pragma once

#include <string>
#include <vector>
#include <unordered_map>
#include <memory>
#include <mutex>
#include <chrono>
#include "DownloadTask.hpp"
#include "NetworkInterface.hpp"
#include "TorrentEngine.hpp"
#include "../storage/Database.hpp"

namespace turbobond {

enum class Category {
    All,
    Compressed,
    Documents,
    Music,
    Programs,
    Video,
    Torrents,
    Other
};

class Orchestrator {
public:
    explicit Orchestrator(const std::string& db_path);
    ~Orchestrator();

    bool init();
    std::string add_download(const std::string& url, const std::string& filename = "", const std::string& dest_dir = "", int64_t total_size = 0,
                             const std::string& cookies = "", const std::string& user_agent = "", const std::string& referer = "");
    std::string add_torrent_file(const std::string& path, const std::string& dest_dir = "");
    std::string add_magnet(const std::string& magnet_uri, const std::string& dest_dir = "");
    bool is_torrent(const std::string& id) const;
    std::shared_ptr<TorrentEngine> get_torrent_engine() { return torrent_engine_; }
    std::string prebuffer_download(const std::string& url, const std::string& filename = "", const std::string& dest_dir = "", int64_t total_size = 0, bool force_new = false,
                                   const std::string& cookies = "", const std::string& user_agent = "", const std::string& referer = "");
    void commit_download(const std::string& id, const std::string& filename = "", const std::string& dest_dir = "");
    void download_later(const std::string& id, const std::string& filename = "", const std::string& dest_dir = "");
    void discard_download(const std::string& id);
    std::shared_ptr<DownloadTask> get_task(const std::string& id);
    bool write_stream_chunk(const std::string& id, const char* data, size_t size, int64_t offset, bool is_eof, int64_t total_size = -1);

    void pause_download(const std::string& id);
    void resume_download(const std::string& id);
    void restart_download(const std::string& id);
    void pause_all();
    void resume_all();
    bool delete_download(const std::string& id, bool delete_file = false);
    void delete_completed();
    bool move_download(const std::string& id, const std::string& new_dir);

    std::vector<DownloadRecord> get_all_downloads();
    std::vector<StreamSegment> get_task_segments(const std::string& id);
    std::vector<NetworkAdapter> get_adapters() const { return adapters_; }
    void register_progress_callback(ProgressCallback cb) { global_callback_ = cb; }

    using NewDownloadRequestCallback = std::function<void(std::string id, std::string url, std::string filename, std::string dest_dir)>;
    void register_new_download_request_callback(NewDownloadRequestCallback cb) { new_download_request_cb_ = cb; }

    using DuplicateDownloadCallback = std::function<void(std::string id, DownloadRecord record, std::string reason)>;
    void register_duplicate_download_callback(DuplicateDownloadCallback cb) { duplicate_cb_ = cb; }

    std::string suggest_subfolder_for_file_pub(const std::string& filename, const std::string& base_dir) { return suggest_subfolder_for_file(filename, base_dir); }
    std::string clean_filename_from_url_pub(const std::string& url) { return clean_filename_from_url(url); }

    bool is_own_download_file(const std::string& id, const std::string& filepath) const;
    static std::string url_decode(const std::string& str);

    void add_bypassed_url(const std::string& url);
    bool is_url_bypassed(const std::string& url) const;
    std::vector<std::string> get_bypassed_urls() const;

    AppSettings get_settings();
    void save_settings(const AppSettings& settings);

    static Category get_category(const std::string& filename);
    static std::string category_to_string(Category cat);
    static void ensure_category_folders(const std::string& base_dir);

private:
    std::string suggest_subfolder_for_file(const std::string& filename, const std::string& base_dir);
    std::string clean_filename_from_url(const std::string& url);

    std::shared_ptr<Database> db_;
    std::shared_ptr<TorrentEngine> torrent_engine_;
    std::vector<NetworkAdapter> adapters_;
    std::unordered_map<std::string, std::shared_ptr<DownloadTask>> tasks_;
    std::unordered_map<std::string, std::chrono::steady_clock::time_point> recent_urls_;
    std::unordered_map<std::string, std::chrono::steady_clock::time_point> bypassed_urls_;
    mutable std::recursive_mutex mutex_;
    ProgressCallback global_callback_;
    NewDownloadRequestCallback new_download_request_cb_;
    DuplicateDownloadCallback duplicate_cb_;
};

} // namespace turbobond
