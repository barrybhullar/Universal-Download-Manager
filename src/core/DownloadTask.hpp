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

class DownloadTask {
public:
    DownloadTask(DownloadRecord record, std::shared_ptr<Database> db, std::vector<NetworkAdapter> adapters);
    ~DownloadTask();

    void start(ProgressCallback callback);
    void pause();
    void cancel();

    const DownloadRecord& get_record() const { return record_; }
    void update_destination(const std::string& filename, const std::string& dir);
    std::vector<StreamSegment> get_segments() const;
    bool is_running() const { return is_running_; }
    bool is_paused() const { return is_paused_; }
    int64_t get_downloaded_size() const { return total_downloaded_.load(); }
    int64_t get_total_size() const { return record_.total_size; }

private:
    void run();
    void run_ytdlp();
    bool is_streaming_url(const std::string& url, const turbobond::AppSettings& settings) const;
    bool probe_remote_file();
    void download_segment(int segment_idx, int64_t start, int64_t end, const std::string& iface_name, void*& persistent_curl, int shared_fd);
    int split_largest_segment(int worker_idx);

    DownloadRecord record_;
    std::shared_ptr<Database> db_;
    std::vector<NetworkAdapter> adapters_;
    std::atomic<bool> is_running_{false};
    std::atomic<bool> is_paused_{false};
    std::atomic<bool> supports_ranges_{true};
    std::atomic<int64_t> total_downloaded_{0};
    std::atomic<pid_t> ytdlp_pid_{0};
    std::atomic<bool> segments_dirty_{false};

    std::vector<StreamSegment> segments_;
    mutable std::mutex segments_mutex_;
    std::vector<std::thread> worker_threads_;
    std::thread monitor_thread_;
    ProgressCallback progress_callback_;
};

} // namespace turbobond
