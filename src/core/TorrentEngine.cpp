#include "TorrentEngine.hpp"
#include <iostream>
#include <sstream>
#include <iomanip>
#include <filesystem>
#include <chrono>
#include <algorithm>

namespace fs = std::filesystem;

namespace turbobond {

static std::string info_hash_to_hex(const lt::info_hash_t& ih) {
    if (ih.has_v1()) {
        char buf[41];
        static const char hex_chars[] = "0123456789abcdef";
        for (int i = 0; i < 20; ++i) {
            uint8_t b = static_cast<uint8_t>(ih.v1[i]);
            buf[i * 2]     = hex_chars[(b >> 4) & 0x0f];
            buf[i * 2 + 1] = hex_chars[b & 0x0f];
        }
        buf[40] = '\0';
        return std::string(buf, 40);
    }
    return "";
}

static std::string generate_random_id() {
    static const char alphanum[] = "0123456789abcdef";
    std::string s;
    s.reserve(16);
    for (int i = 0; i < 16; ++i) {
        s += alphanum[rand() % 16];
    }
    return s;
}

TorrentEngine::TorrentEngine(std::shared_ptr<Database> db, const std::string& resume_dir)
    : db_(db), resume_dir_(resume_dir) {
    fs::create_directories(resume_dir_);
}

TorrentEngine::~TorrentEngine() {
    stop();
}

bool TorrentEngine::init() {
    if (session_) return true;

    lt::settings_pack pack;
    pack.set_bool(lt::settings_pack::enable_dht, true);
    pack.set_bool(lt::settings_pack::enable_lsd, true);
    pack.set_bool(lt::settings_pack::enable_upnp, true);
    pack.set_bool(lt::settings_pack::enable_natpmp, true);
    pack.set_int(lt::settings_pack::alert_mask,
                 lt::alert_category::status |
                 lt::alert_category::error |
                 lt::alert_category::storage);

    pack.set_int(lt::settings_pack::download_rate_limit, 0);
    pack.set_int(lt::settings_pack::upload_rate_limit, 0);

    session_ = std::make_unique<lt::session>(pack);
    is_running_ = true;

    alert_thread_ = std::thread([this]() {
        alert_loop();
    });

    return true;
}

void TorrentEngine::stop() {
    if (!is_running_) return;
    is_running_ = false;

    if (session_) {
        pause_all();
    }

    if (alert_thread_.joinable()) {
        alert_thread_.join();
    }

    std::lock_guard<std::recursive_mutex> lock(mutex_);
    handles_.clear();
    id_to_hash_.clear();
    hash_to_id_.clear();
    records_.clear();
    session_.reset();
}

std::string TorrentEngine::get_resume_path(const std::string& id) const {
    return (fs::path(resume_dir_) / (id + ".fastresume")).string();
}

std::string TorrentEngine::add_magnet(const std::string& magnet_uri, const std::string& save_dir, const std::string& custom_id) {
    if (!session_) init();

    lt::error_code ec;
    lt::add_torrent_params atp = lt::parse_magnet_uri(magnet_uri, ec);
    if (ec) {
        std::cerr << "[TorrentEngine] parse_magnet_uri error: " << ec.message() << std::endl;
        return "";
    }

    std::string id = custom_id.empty() ? generate_random_id() : custom_id;
    std::string hash_str = info_hash_to_hex(atp.info_hashes);

    std::error_code dir_ec;
    std::string abs_save_dir = fs::weakly_canonical(fs::absolute(save_dir, dir_ec), dir_ec).string();
    if (abs_save_dir.empty()) abs_save_dir = fs::temp_directory_path(dir_ec).string();
    fs::create_directories(abs_save_dir, dir_ec);
    atp.save_path = abs_save_dir;

    std::string resume_file = get_resume_path(id);
    if (fs::exists(resume_file)) {
        try {
            std::vector<char> buf(fs::file_size(resume_file));
            FILE* f = fopen(resume_file.c_str(), "rb");
            if (f) {
                size_t read_bytes = fread(buf.data(), 1, buf.size(), f);
                fclose(f);
                if (read_bytes == buf.size()) {
                    lt::error_code rec;
                    lt::add_torrent_params loaded = lt::read_resume_data(buf, rec);
                    if (!rec) {
                        loaded.save_path = save_dir;
                        atp = loaded;
                    }
                }
            }
        } catch (...) {}
    }

    lt::torrent_handle handle;
    try {
        handle = session_->add_torrent(atp);
    } catch (const std::exception& e) {
        std::cerr << "[TorrentEngine] add_torrent error: " << e.what() << std::endl;
        return "";
    }

    DownloadRecord rec;
    rec.id = id;
    rec.source_url = magnet_uri;
    rec.destination_dir = save_dir;
    rec.filename = atp.name.empty() ? ("Torrent_" + id.substr(0, 8)) : atp.name;
    rec.total_size = 0;
    rec.downloaded_size = 0;
    rec.progress = 0.0f;
    rec.speed_bps = 0;
    rec.status = "metadata";

    auto t = std::time(nullptr);
    auto tm = *std::localtime(&t);
    std::ostringstream oss;
    oss << std::put_time(&tm, "%Y-%m-%d %H:%M:%S");
    rec.created_at = oss.str();

    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        handles_[id] = handle;
        id_to_hash_[id] = hash_str;
        hash_to_id_[hash_str] = id;
        records_[id] = rec;
    }

    if (db_) {
        db_->save_download(rec);
    }

    return id;
}

std::string TorrentEngine::add_torrent_file(const std::string& torrent_path, const std::string& save_dir, const std::string& custom_id) {
    if (!session_) init();

    lt::error_code ec;
    lt::load_torrent_limits limits;
    lt::add_torrent_params atp = lt::load_torrent_file(torrent_path, ec, limits);
    if (ec) {
        std::cerr << "[TorrentEngine] load_torrent_file error: " << ec.message() << std::endl;
        return "";
    }

    std::string id = custom_id.empty() ? generate_random_id() : custom_id;
    std::string hash_str = info_hash_to_hex(atp.info_hashes);

    std::error_code dir_ec;
    std::string abs_save_dir = fs::weakly_canonical(fs::absolute(save_dir, dir_ec), dir_ec).string();
    if (abs_save_dir.empty()) abs_save_dir = fs::temp_directory_path(dir_ec).string();
    fs::create_directories(abs_save_dir, dir_ec);
    atp.save_path = abs_save_dir;

    std::string resume_file = get_resume_path(id);
    if (fs::exists(resume_file)) {
        try {
            std::vector<char> buf(fs::file_size(resume_file));
            FILE* f = fopen(resume_file.c_str(), "rb");
            if (f) {
                size_t read_bytes = fread(buf.data(), 1, buf.size(), f);
                fclose(f);
                if (read_bytes == buf.size()) {
                    lt::error_code rec;
                    lt::add_torrent_params loaded = lt::read_resume_data(buf, rec);
                    if (!rec) {
                        loaded.save_path = save_dir;
                        atp = loaded;
                    }
                }
            }
        } catch (...) {}
    }

    lt::torrent_handle handle;
    try {
        handle = session_->add_torrent(atp);
    } catch (const std::exception& e) {
        std::cerr << "[TorrentEngine] add_torrent error: " << e.what() << std::endl;
        return "";
    }

    DownloadRecord rec;
    rec.id = id;
    rec.source_url = torrent_path;
    rec.destination_dir = save_dir;
    rec.filename = atp.name.empty() ? fs::path(torrent_path).filename().string() : atp.name;
    rec.total_size = atp.ti ? atp.ti->total_size() : 0;
    rec.downloaded_size = 0;
    rec.progress = 0.0f;
    rec.speed_bps = 0;
    rec.status = "downloading";

    auto t = std::time(nullptr);
    auto tm = *std::localtime(&t);
    std::ostringstream oss;
    oss << std::put_time(&tm, "%Y-%m-%d %H:%M:%S");
    rec.created_at = oss.str();

    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        handles_[id] = handle;
        id_to_hash_[id] = hash_str;
        hash_to_id_[hash_str] = id;
        records_[id] = rec;
    }

    if (db_) {
        db_->save_download(rec);
    }

    return id;
}

bool TorrentEngine::has_torrent(const std::string& id) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return handles_.find(id) != handles_.end();
}

void TorrentEngine::pause(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = handles_.find(id);
    if (it != handles_.end() && it->second.is_valid()) {
        it->second.unset_flags(lt::torrent_flags::auto_managed);
        it->second.pause();
        if (records_.find(id) != records_.end()) {
            records_[id].status = "paused";
            records_[id].speed_bps = 0;
            if (db_) db_->update_status(id, "paused");
        }
    }
}

void TorrentEngine::resume(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = handles_.find(id);
    if (it != handles_.end() && it->second.is_valid()) {
        it->second.set_flags(lt::torrent_flags::auto_managed);
        it->second.resume();
        if (records_.find(id) != records_.end()) {
            records_[id].status = "downloading";
            if (db_) db_->update_status(id, "downloading");
        }
    }
}

void TorrentEngine::remove(const std::string& id, bool delete_files) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = handles_.find(id);
    if (it != handles_.end()) {
        if (session_ && it->second.is_valid()) {
            session_->remove_torrent(it->second, delete_files ? lt::session::delete_files : lt::remove_flags_t{});
        }
        std::string h = id_to_hash_[id];
        handles_.erase(it);
        id_to_hash_.erase(id);
        hash_to_id_.erase(h);
        records_.erase(id);

        std::string rpath = get_resume_path(id);
        if (fs::exists(rpath)) {
            fs::remove(rpath);
        }
    }
}

void TorrentEngine::pause_all() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    for (auto& [id, h] : handles_) {
        if (h.is_valid()) {
            h.unset_flags(lt::torrent_flags::auto_managed);
            h.pause();
            if (records_.find(id) != records_.end()) {
                records_[id].status = "paused";
                records_[id].speed_bps = 0;
                if (db_) db_->update_status(id, "paused");
            }
        }
    }
}

void TorrentEngine::resume_all() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    for (auto& [id, h] : handles_) {
        if (h.is_valid()) {
            h.set_flags(lt::torrent_flags::auto_managed);
            h.resume();
            if (records_.find(id) != records_.end()) {
                records_[id].status = "downloading";
                if (db_) db_->update_status(id, "downloading");
            }
        }
    }
}

void TorrentEngine::set_download_limit(int bytes_per_sec) {
    if (!session_) return;
    lt::settings_pack pack;
    pack.set_int(lt::settings_pack::download_rate_limit, bytes_per_sec);
    session_->apply_settings(pack);
}

void TorrentEngine::set_upload_limit(int bytes_per_sec) {
    if (!session_) return;
    lt::settings_pack pack;
    pack.set_int(lt::settings_pack::upload_rate_limit, bytes_per_sec);
    session_->apply_settings(pack);
}

void TorrentEngine::set_torrent_download_limit(const std::string& id, int bytes_per_sec) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = handles_.find(id);
    if (it != handles_.end() && it->second.is_valid()) {
        it->second.set_download_limit(bytes_per_sec);
    }
}

void TorrentEngine::set_sequential(const std::string& id, bool sequential) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = handles_.find(id);
    if (it != handles_.end() && it->second.is_valid()) {
        if (sequential) {
            it->second.set_flags(lt::torrent_flags::sequential_download);
        } else {
            it->second.unset_flags(lt::torrent_flags::sequential_download);
        }
    }
}

void TorrentEngine::recheck(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = handles_.find(id);
    if (it != handles_.end() && it->second.is_valid()) {
        it->second.force_recheck();
    }
}

std::string TorrentEngine::format_eta(int64_t remaining_bytes, int64_t speed_bps) {
    if (speed_bps <= 0 || remaining_bytes <= 0) return "--:--:--";
    int64_t secs = remaining_bytes / speed_bps;
    if (secs > 86400 * 7) return "> 1 week";
    int64_t h = secs / 3600;
    int64_t m = (secs % 3600) / 60;
    int64_t s = secs % 60;
    char buf[64];
    snprintf(buf, sizeof(buf), "%02lld:%02lld:%02lld", h, m, s);
    return std::string(buf);
}

std::vector<StreamSegment> TorrentEngine::get_segments(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = handles_.find(id);
    if (it == handles_.end() || !it->second.is_valid()) return {};

    lt::torrent_status st = it->second.status();
    std::vector<StreamSegment> segs;
    int num_segs = 4;
    int64_t total = st.total_wanted;
    if (total <= 0) total = st.total_done;
    int64_t chunk = total > 0 ? (total / num_segs) : 0;

    for (int i = 0; i < num_segs; ++i) {
        StreamSegment s;
        s.id = i + 1;
        s.start_byte = i * chunk;
        s.end_byte = (i == num_segs - 1 && total > 0) ? (total - 1) : ((i + 1) * chunk - 1);
        float seg_prog = std::clamp(st.progress * 4.0f - i, 0.0f, 1.0f);
        s.downloaded_bytes = static_cast<int64_t>(seg_prog * (s.end_byte - s.start_byte + 1));
        s.status = (st.state == lt::torrent_status::seeding) ? "done" :
                   (st.state == lt::torrent_status::downloading) ? "downloading" : "idle";
        s.bound_interface = "auto";
        segs.push_back(s);
    }
    return segs;
}

TorrentInfoSummary TorrentEngine::get_summary(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = handles_.find(id);
    if (it == handles_.end() || !it->second.is_valid()) return {};

    lt::torrent_status st = it->second.status();
    TorrentInfoSummary sum;
    sum.id = id;
    sum.name = st.name;
    sum.info_hash = info_hash_to_hex(st.info_hashes);
    sum.total_size = st.total_wanted;
    sum.downloaded_bytes = st.total_done;
    sum.uploaded_bytes = st.total_upload;
    sum.num_peers = st.num_peers;
    sum.num_seeds = st.num_seeds;
    sum.download_rate = st.download_payload_rate;
    sum.upload_rate = st.upload_payload_rate;
    sum.progress = st.progress;
    sum.is_paused = (st.flags & lt::torrent_flags::paused) != lt::torrent_flags_t{};
    sum.is_finished = (st.state == lt::torrent_status::seeding || st.state == lt::torrent_status::finished);

    switch (st.state) {
        case lt::torrent_status::checking_files: sum.state = "checking"; break;
        case lt::torrent_status::downloading_metadata: sum.state = "metadata"; break;
        case lt::torrent_status::downloading: sum.state = "downloading"; break;
        case lt::torrent_status::finished: sum.state = "finished"; break;
        case lt::torrent_status::seeding: sum.state = "seeding"; break;
        case lt::torrent_status::checking_resume_data: sum.state = "checking_resume"; break;
        default: sum.state = "queued"; break;
    }
    return sum;
}

void TorrentEngine::apply_network_interfaces(const std::vector<NetworkAdapter>& adapters) {
    if (!session_) return;
    std::string out_devs;
    for (const auto& a : adapters) {
        if (a.is_up && !a.ip.empty() && a.ip != "127.0.0.1") {
            if (!out_devs.empty()) out_devs += ",";
            out_devs += a.name;
        }
    }
    if (!out_devs.empty()) {
        lt::settings_pack pack;
        pack.set_str(lt::settings_pack::outgoing_interfaces, out_devs);
        session_->apply_settings(pack);
    }
}

void TorrentEngine::save_resume_data(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = handles_.find(id);
    if (it != handles_.end() && it->second.is_valid()) {
        it->second.save_resume_data(lt::torrent_handle::save_info_dict);
    }
}

void TorrentEngine::alert_loop() {
    while (is_running_) {
        if (!session_) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            continue;
        }

        bool no_torrents = false;
        {
            std::lock_guard<std::recursive_mutex> lock(mutex_);
            no_torrents = handles_.empty();
        }
        if (no_torrents) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1000));
            continue;
        }

        session_->post_torrent_updates();

        std::vector<lt::alert*> alerts;
        session_->pop_alerts(&alerts);

        for (lt::alert* a : alerts) {
            if (lt::metadata_received_alert* p = lt::alert_cast<lt::metadata_received_alert>(a)) {
                std::string h = info_hash_to_hex(p->handle.info_hashes());
                std::lock_guard<std::recursive_mutex> lock(mutex_);
                auto it = hash_to_id_.find(h);
                if (it != hash_to_id_.end()) {
                    std::string id = it->second;
                    if (records_.find(id) != records_.end()) {
                        auto ti = p->handle.torrent_file();
                        if (ti) {
                            records_[id].filename = ti->name();
                            records_[id].total_size = ti->total_size();
                            records_[id].status = "downloading";
                            if (db_) {
                                db_->update_progress(id, records_[id].downloaded_size, records_[id].total_size,
                                                     records_[id].progress, records_[id].speed_bps, "downloading");
                            }
                        }
                    }
                }
            } else if (lt::save_resume_data_alert* p = lt::alert_cast<lt::save_resume_data_alert>(a)) {
                std::string h = info_hash_to_hex(p->handle.info_hashes());
                std::string id;
                {
                    std::lock_guard<std::recursive_mutex> lock(mutex_);
                    auto it = hash_to_id_.find(h);
                    if (it != hash_to_id_.end()) id = it->second;
                }
                if (!id.empty()) {
                    std::vector<char> buf = lt::write_resume_data_buf(p->params);
                    std::string rpath = get_resume_path(id);
                    FILE* f = fopen(rpath.c_str(), "wb");
                    if (f) {
                        fwrite(buf.data(), 1, buf.size(), f);
                        fclose(f);
                    }
                }
            } else if (lt::torrent_finished_alert* p = lt::alert_cast<lt::torrent_finished_alert>(a)) {
                std::string h = info_hash_to_hex(p->handle.info_hashes());
                std::lock_guard<std::recursive_mutex> lock(mutex_);
                auto it = hash_to_id_.find(h);
                if (it != hash_to_id_.end()) {
                    std::string id = it->second;
                    if (records_.find(id) != records_.end()) {
                        records_[id].status = "completed";
                        records_[id].progress = 100.0f;
                        records_[id].speed_bps = 0;
                        records_[id].eta = "Done";
                        if (db_) {
                            db_->update_status(id, "completed");
                        }
                    }
                }
            } else if (lt::state_update_alert* p = lt::alert_cast<lt::state_update_alert>(a)) {
                for (const auto& st : p->status) {
                    std::string h = info_hash_to_hex(st.info_hashes);
                    DownloadRecord rec_copy;
                    std::vector<StreamSegment> segs_copy;
                    TorrentProgressCallback cb_copy;
                    bool should_fire = false;
                    {
                        std::lock_guard<std::recursive_mutex> lock(mutex_);
                        auto it = hash_to_id_.find(h);
                        if (it != hash_to_id_.end()) {
                            std::string id = it->second;
                            if (records_.find(id) != records_.end()) {
                                DownloadRecord& rec = records_[id];
                                rec.downloaded_size = st.total_done;
                                if (st.total_wanted > 0) rec.total_size = st.total_wanted;
                                rec.progress = st.progress * 100.0f;
                                rec.speed_bps = st.download_payload_rate;
                                int64_t remaining = rec.total_size > rec.downloaded_size ? (rec.total_size - rec.downloaded_size) : 0;
                                rec.eta = format_eta(remaining, rec.speed_bps);

                                if (st.state == lt::torrent_status::seeding || st.state == lt::torrent_status::finished) {
                                    rec.status = "completed";
                                } else if (st.flags & lt::torrent_flags::paused) {
                                    rec.status = "paused";
                                } else if (st.state == lt::torrent_status::downloading_metadata) {
                                    rec.status = "metadata";
                                } else {
                                    rec.status = "downloading";
                                }

                                if (db_) {
                                    db_->update_progress(id, rec.downloaded_size, rec.total_size, rec.progress, rec.speed_bps, rec.status);
                                }

                                if (progress_callback_) {
                                    cb_copy = progress_callback_;
                                    rec_copy = rec;
                                    segs_copy = get_segments(id);
                                    should_fire = true;
                                }
                            }
                        }
                    }
                    if (should_fire && cb_copy) {
                        cb_copy(rec_copy, segs_copy);
                    }
                }
            }
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
}

} // namespace turbobond
