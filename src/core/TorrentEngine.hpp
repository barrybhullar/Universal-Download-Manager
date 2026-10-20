#pragma once

#include <string>
#include <vector>
#include <unordered_map>
#include <memory>
#include <mutex>
#include <thread>
#include <atomic>
#include <functional>

#include <libtorrent/session.hpp>
#include <libtorrent/torrent_handle.hpp>
#include <libtorrent/torrent_status.hpp>
#include <libtorrent/add_torrent_params.hpp>
#include <libtorrent/magnet_uri.hpp>
#include <libtorrent/load_torrent.hpp>
#include <libtorrent/read_resume_data.hpp>
#include <libtorrent/write_resume_data.hpp>
#include <libtorrent/alert_types.hpp>

#include "../storage/Database.hpp"
#include "NetworkInterface.hpp"

namespace turbobond {

using TorrentProgressCallback = std::function<void(const DownloadRecord& dl, const std::vector<StreamSegment>& segments)>;

struct TorrentInfoSummary {
    std::string id;
    std::string name;
    std::string info_hash;
    int64_t total_size{0};
    int64_t downloaded_bytes{0};
    int64_t uploaded_bytes{0};
    int num_peers{0};
    int num_seeds{0};
    int download_rate{0};
    int upload_rate{0};
    float progress{0.0f};
    std::string state;
    bool is_paused{false};
    bool is_finished{false};
};

class TorrentEngine {
public:
    TorrentEngine(std::shared_ptr<Database> db, const std::string& resume_dir);
    ~TorrentEngine();

    bool init();
    void stop();

    std::string add_magnet(const std::string& magnet_uri, const std::string& save_dir, const std::string& custom_id = "");
    std::string add_torrent_file(const std::string& torrent_path, const std::string& save_dir, const std::string& custom_id = "");

    bool has_torrent(const std::string& id) const;
    void pause(const std::string& id);
    void resume(const std::string& id);
    void remove(const std::string& id, bool delete_files = false);
    void pause_all();
    void resume_all();

    void set_download_limit(int bytes_per_sec);
    void set_upload_limit(int bytes_per_sec);
    void set_torrent_download_limit(const std::string& id, int bytes_per_sec);
    void set_sequential(const std::string& id, bool sequential);
    void recheck(const std::string& id);

    std::vector<StreamSegment> get_segments(const std::string& id);
    TorrentInfoSummary get_summary(const std::string& id);

    void register_callback(TorrentProgressCallback cb) {
        progress_callback_ = cb;
    }

    void apply_network_interfaces(const std::vector<NetworkAdapter>& adapters);

private:
    void alert_loop();
    void save_resume_data(const std::string& id);
    std::string get_resume_path(const std::string& id) const;
    static std::string format_eta(int64_t remaining_bytes, int64_t speed_bps);

    std::shared_ptr<Database> db_;
    std::string resume_dir_;
    std::unique_ptr<lt::session> session_;

    mutable std::recursive_mutex mutex_;
    std::unordered_map<std::string, lt::torrent_handle> handles_;
    std::unordered_map<std::string, std::string> id_to_hash_;
    std::unordered_map<std::string, std::string> hash_to_id_;
    std::unordered_map<std::string, DownloadRecord> records_;

    std::thread alert_thread_;
    std::atomic<bool> is_running_{false};
    TorrentProgressCallback progress_callback_;
};

} // namespace turbobond
