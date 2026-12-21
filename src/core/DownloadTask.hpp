#pragma once

#include <string>
#include <vector>
#include <memory>
#include <thread>
#include <atomic>
#include <functional>
#include "../storage/Database.hpp"
#include "NetworkInterface.hpp"

namespace turbobond {

using ProgressCallback = std::function<void(const DownloadRecord& dl, const std::vector<StreamSegment>& segments)>;

class DownloadTask : public std::enable_shared_from_this<DownloadTask> {
public:
    DownloadTask(DownloadRecord record, std::shared_ptr<Database> db, std::vector<NetworkAdapter> adapters,
                 const std::string& cookies = "", const std::string& user_agent = "", const std::string& referer = "");
    ~DownloadTask();

    void start(ProgressCallback callback);
    void pause();
    void cancel();
    void async_probe();

    DownloadRecord get_record() const;
    void update_destination(const std::string& filename, const std::string& dir);
    std::vector<StreamSegment> get_segments() const;
    bool is_running() const { return is_running_; }
    bool is_paused() const { return is_paused_; }
    bool is_probing() const { return is_probing_; }
    void set_probing(bool p) { is_probing_ = p; }
    bool is_stream_tunnel() const { return is_stream_tunnel_; }
    void set_stream_tunnel(bool val) { is_stream_tunnel_ = val; }
    bool write_stream_chunk(const char* data, size_t size, int64_t offset, bool is_eof, int64_t total_size = -1);
    int get_last_http_code() const { return last_http_code_.load(); }
    int64_t get_downloaded_size() const { return total_downloaded_.load(); }
    int64_t get_total_size() const;
    bool probe_remote_file();

private:
    void run();
    void run_ytdlp();
    bool is_streaming_url(const std::string& url, const turbobond::AppSettings& settings) const;
    void download_segment(int segment_idx, int64_t start, int64_t end, const std::string& iface_name, void*& persistent_curl, int shared_fd);
    int split_largest_segment(int worker_idx);

    DownloadRecord record_;
    mutable std::mutex record_mutex_;
    std::shared_ptr<Database> db_;
    std::vector<NetworkAdapter> adapters_;
    std::string cookies_;
    std::string user_agent_;
    std::string referer_;
    std::atomic<bool> is_running_{false};
    std::atomic<bool> is_paused_{false};
    std::atomic<bool> is_probing_{false};
    std::atomic<bool> probed_{false};
    std::atomic<bool> is_stream_tunnel_{false};
    std::atomic<bool> supports_ranges_{true};
    std::atomic<int64_t> total_downloaded_{0};
    std::atomic<int64_t> ytdlp_pid_{0};
    std::atomic<bool> segments_dirty_{false};
    std::atomic<int> fatal_auth_errors_{0};
    std::atomic<int> consecutive_auth_errors_{0};
    std::atomic<int> last_http_code_{0};

    int stream_fd_{-1};
    std::mutex stream_mutex_;
    std::chrono::steady_clock::time_point last_stream_speed_calc_{};
    int64_t last_stream_bytes_{0};

    std::vector<StreamSegment> segments_;
    mutable std::mutex segments_mutex_;
    std::vector<std::thread> worker_threads_;
    std::thread monitor_thread_;
    ProgressCallback progress_callback_;
};

} // namespace turbobond
