#include "Orchestrator.hpp"
#ifndef _WIN32
#include <pwd.h>
#include <unistd.h>
#endif
#include <random>
#include <sstream>
#include <iomanip>
#include <iostream>
#include <filesystem>
#include <algorithm>

namespace turbobond {

static std::string generate_id() {
    std::random_device rd;
    std::mt19937_64 gen(rd());
    std::uniform_int_distribution<uint64_t> dis;

    std::stringstream ss;
    ss << std::hex << std::setfill('0');
    ss << std::setw(8) << (dis(gen) & 0xFFFFFFFF) << "-"
       << std::setw(4) << (dis(gen) & 0xFFFF) << "-"
       << std::setw(4) << ((dis(gen) & 0x0FFF) | 0x4000) << "-"
       << std::setw(4) << ((dis(gen) & 0x3FFF) | 0x8000) << "-"
       << std::setw(12) << (dis(gen) & 0xFFFFFFFFFFFF);
    return ss.str();
}

Orchestrator::Orchestrator(const std::string& db_path) {
    db_ = std::make_shared<Database>(db_path);
#ifdef _WIN32
    const char* local_app = std::getenv("LOCALAPPDATA");
    std::string base = local_app ? std::string(local_app) : ".";
    std::string resume_dir = base + "\\UDM\\torrents";
#else
    std::string home = "/tmp";
    struct passwd* pw = getpwuid(getuid());
    if (pw && pw->pw_dir) {
        home = pw->pw_dir;
    }
    std::string resume_dir = home + "/Library/Application Support/UDM/torrents";
#endif
    torrent_engine_ = std::make_shared<TorrentEngine>(db_, resume_dir);
}

Orchestrator::~Orchestrator() {
    pause_all();
}

bool Orchestrator::init() {
    if (!db_->init()) {
        return false;
    }

    adapters_ = NetworkManager::get_active_adapters();
    std::cout << "[UDM] Active adapters: " << adapters_.size() << std::endl;
    for (const auto& a : adapters_) {
        std::cout << "  - " << a.name << " (" << a.type << ") IP: " << a.ip << std::endl;
    }

    torrent_engine_->init();
    torrent_engine_->apply_network_interfaces(adapters_);
    torrent_engine_->register_callback([this](const DownloadRecord& rec, const std::vector<StreamSegment>& segs) {
        if (global_callback_) {
            global_callback_(rec, segs);
        }
    });

    // Recover incomplete downloads from database
    auto saved = db_->get_all_downloads();
    for (const auto& dl : saved) {
        // Auto-heal: if all bytes were downloaded and file exists with exact size, mark completed!
        if (dl.total_size > 0 && dl.downloaded_size >= dl.total_size) {
            std::string path = dl.destination_dir + "/" + dl.filename;
            std::error_code ec;
            auto sz = std::filesystem::file_size(path, ec);
            if (!ec && sz >= static_cast<uintmax_t>(dl.total_size)) {
                db_->update_progress(dl.id, dl.total_size, dl.total_size, 100.0, 0, "completed");
                continue;
            }
        }
        if (dl.status == "downloading" || dl.status == "queued") {
            db_->update_progress(dl.id, dl.downloaded_size, dl.total_size, dl.progress, 0, "paused");
        }
    }

    // Ensure category subfolders exist in default download dir
    AppSettings settings = db_->get_settings();
    ensure_category_folders(settings.default_download_dir);

    return true;
}

void Orchestrator::ensure_category_folders(const std::string& base_dir) {
    if (base_dir.empty()) return;
    std::vector<std::string> subfolders = {
        "Audio",
        "Video",
        "Compressed",
        "Documents",
        "Programs",
        "Torrents",
        "General"
    };
    for (const auto& sub : subfolders) {
        std::error_code ec;
        std::filesystem::create_directories(base_dir + "/" + sub, ec);
    }
}

Category Orchestrator::get_category(const std::string& filename) {
    std::string lower = filename;
    for (auto& c : lower) c = std::tolower(c);

    if (lower.starts_with("magnet:?") || lower.ends_with(".torrent") || lower.find(".torrent") != std::string::npos) {
        return Category::Torrents;
    }

    // Extract file extension strictly
    std::string ext = "";
    size_t last_dot = lower.rfind('.');
    if (last_dot != std::string::npos && last_dot + 1 < lower.length()) {
        ext = lower.substr(last_dot + 1);
        size_t q = ext.find_first_of("?# /\\");
        if (q != std::string::npos) ext = ext.substr(0, q);
    }

    // 1. Compressed Archives (MUST be evaluated by extension first so archives never become Video/Audio)
    if (ext == "zip" || ext == "rar" || ext == "7z" || ext == "tar" || ext == "gz" ||
        ext == "bz2" || ext == "xz" || ext == "tgz" || ext == "iso" || ext == "zst" ||
        ext == "cab" || ext == "7zip") {
        return Category::Compressed;
    }

    // 2. Programs / Installers / Binaries
    if (ext == "dmg" || ext == "pkg" || ext == "exe" || ext == "app" || ext == "msi" ||
        ext == "apk" || ext == "deb" || ext == "rpm" || ext == "jar") {
        return Category::Programs;
    }

    // 3. Documents
    if (ext == "pdf" || ext == "docx" || ext == "doc" || ext == "txt" || ext == "xlsx" ||
        ext == "xls" || ext == "pptx" || ext == "ppt" || ext == "csv" || ext == "epub" ||
        ext == "rtf" || ext == "odt" || ext == "json" || ext == "xml" || ext == "md" ||
        ext == "pages" || ext == "numbers" || ext == "key") {
        return Category::Documents;
    }

    // 4. Music / Audio
    if (ext == "mp3" || ext == "flac" || ext == "wav" || ext == "aac" || ext == "m4a" ||
        ext == "ogg" || ext == "opus" || ext == "wma" || ext == "alac" || ext == "aiff" ||
        ext == "mid" || ext == "midi" || ext == "m4b") {
        return Category::Music;
    }

    // 5. Video
    if (ext == "mp4" || ext == "mkv" || ext == "mov" || ext == "avi" || ext == "webm" ||
        ext == "flv" || ext == "wmv" || ext == "m4v" || ext == "3gp" || ext == "ts" ||
        ext == "mpg" || ext == "mpeg" || ext == "vob" || ext == "m2ts") {
        return Category::Video;
    }

    // 6. Generic .bin: binary installer
    if (ext == "bin") {
        return Category::Programs;
    }

    // 7. Fallback hints ONLY if file had NO extension at all
    if (ext.empty()) {
        if (lower.find("youtube_video") != std::string::npos || lower.find("video_") != std::string::npos) {
            return Category::Video;
        }
        if (lower.find("youtube_audio") != std::string::npos || lower.find("audio_") != std::string::npos) {
            return Category::Music;
        }
    }

    return Category::Other;
}

std::string Orchestrator::category_to_string(Category cat) {
    switch (cat) {
        case Category::All: return "All Downloads";
        case Category::Compressed: return "Compressed";
        case Category::Documents: return "Documents";
        case Category::Music: return "Audio";
        case Category::Programs: return "Programs";
        case Category::Video: return "Video";
        case Category::Torrents: return "Torrents";
        default: return "General";
    }
}

std::string Orchestrator::suggest_subfolder_for_file(const std::string& filename, const std::string& base_dir) {
    Category cat = get_category(filename);
    std::string sub = category_to_string(cat);
    std::string target = base_dir + "/" + sub;
    std::error_code ec;
    std::filesystem::create_directories(target, ec);
    return target;
}

std::string Orchestrator::url_decode(const std::string& str) {
    std::string out;
    out.reserve(str.length());
    for (size_t i = 0; i < str.length(); ++i) {
        if (str[i] == '%' && i + 2 < str.length()) {
            int hex_val = 0;
            std::istringstream hex_stream(str.substr(i + 1, 2));
            if (hex_stream >> std::hex >> hex_val) {
                out += static_cast<char>(hex_val);
                i += 2;
                continue;
            }
        } else if (str[i] == '+') {
            out += ' ';
            continue;
        }
        out += str[i];
    }
    return out;
}

std::string Orchestrator::clean_filename_from_url(const std::string& url) {
    std::string lower_url = url;
    for (auto& c : lower_url) c = std::tolower(c);

    // 1. Check for filename / file / title in query parameters
    auto extract_query_param = [](const std::string& u, const std::string& key) -> std::string {
        size_t p = u.find(key + "=");
        if (p == std::string::npos) return "";
        size_t start = p + key.length() + 1;
        size_t end = u.find('&', start);
        std::string val = u.substr(start, (end == std::string::npos) ? std::string::npos : (end - start));
        return url_decode(val);
    };

    std::string param_fn = extract_query_param(url, "filename");
    if (param_fn.empty()) param_fn = extract_query_param(url, "file");
    if (param_fn.empty()) param_fn = extract_query_param(url, "title");
    if (!param_fn.empty()) {
        if (param_fn.find('.') != std::string::npos) {
            return param_fn;
        }
        if (lower_url.find("mime=audio") != std::string::npos || lower_url.find("mime%2faudio") != std::string::npos) {
            return param_fn + ".m4a";
        }
        return param_fn + ".mp4";
    }

    // 2. Check path portion
    std::string clean = url;
    size_t qpos = clean.find('?');
    if (qpos != std::string::npos) {
        clean = clean.substr(0, qpos);
    }
    size_t spos = clean.rfind('/');
    if (spos != std::string::npos && spos + 1 < clean.length()) {
        std::string name = clean.substr(spos + 1);
        if (!name.empty() && name.find('.') != std::string::npos) {
            return url_decode(name);
        }
    }

    // 3. YouTube / Streaming video detection
    auto ts = std::to_string(std::chrono::system_clock::now().time_since_epoch().count() % 1000000);
    if (lower_url.find("googlevideo") != std::string::npos || lower_url.find("youtube.com") != std::string::npos || lower_url.find("videoplayback") != std::string::npos) {
        if (lower_url.find("mime=audio") != std::string::npos || lower_url.find("mime%2faudio") != std::string::npos) {
            return "YouTube_Audio_" + ts + ".m4a";
        }
        if (lower_url.find("webm") != std::string::npos) {
            return "YouTube_Video_" + ts + ".webm";
        }
        return "YouTube_Video_" + ts + ".mp4";
    }

    if (lower_url.find("mime=video") != std::string::npos || lower_url.find("mime%2fvideo") != std::string::npos) {
        return "Video_" + ts + ".mp4";
    }
    if (lower_url.find("mime=audio") != std::string::npos || lower_url.find("mime%2faudio") != std::string::npos) {
        return "Audio_" + ts + ".mp3";
    }

    // 4. Format / Export parameter check (e.g. Google Sheets / Docs export?format=pdf)
    std::string fmt = extract_query_param(url, "format");
    if (fmt.empty()) fmt = extract_query_param(url, "export");
    if (fmt.empty()) fmt = extract_query_param(url, "type");
    if (!fmt.empty()) {
        std::string lower_fmt = fmt;
        for (auto& c : lower_fmt) c = std::tolower(c);
        if (lower_fmt == "pdf" || lower_fmt == "xlsx" || lower_fmt == "csv" || lower_fmt == "docx" || lower_fmt == "zip" || lower_fmt == "tsv" || lower_fmt == "ods" || lower_fmt == "odt") {
            return "Document_" + ts + "." + lower_fmt;
        }
    }

    return "download_" + ts + ".bin";
}

std::string Orchestrator::add_download(const std::string& url, const std::string& filename, const std::string& dest_dir, int64_t total_size,
                                       const std::string& cookies, const std::string& user_agent, const std::string& referer) {
    if (url.starts_with("magnet:?")) {
        return add_magnet(url, dest_dir);
    }
    if ((url.ends_with(".torrent") || filename.ends_with(".torrent")) && std::filesystem::exists(url)) {
        return add_torrent_file(url, dest_dir);
    }
    return prebuffer_download(url, filename, dest_dir, total_size, false, cookies, user_agent, referer);
}

std::string Orchestrator::add_torrent_file(const std::string& path, const std::string& dest_dir) {
    AppSettings settings = db_->get_settings();
    std::string base_dir = dest_dir.empty() ? (settings.default_download_dir + "/Torrents") : dest_dir;
    std::error_code ec;
    std::filesystem::create_directories(base_dir, ec);
    return torrent_engine_->add_torrent_file(path, base_dir);
}

std::string Orchestrator::add_magnet(const std::string& magnet_uri, const std::string& dest_dir) {
    AppSettings settings = db_->get_settings();
    std::string base_dir = dest_dir.empty() ? (settings.default_download_dir + "/Torrents") : dest_dir;
    std::error_code ec;
    std::filesystem::create_directories(base_dir, ec);
    return torrent_engine_->add_magnet(magnet_uri, base_dir);
}

bool Orchestrator::is_torrent(const std::string& id) const {
    return torrent_engine_ && torrent_engine_->has_torrent(id);
}

std::string Orchestrator::prebuffer_download(const std::string& url, const std::string& filename, const std::string& dest_dir, int64_t total_size, bool force_new,
                                             const std::string& cookies, const std::string& user_agent, const std::string& referer) {
    NewDownloadRequestCallback cb_to_fire;
    std::string rec_id, rec_url, rec_filename, rec_dest_dir;

    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);

        // Duplicate Check (unless explicitly forced)
        if (!force_new) {
            // 1. Is there an active download already in progress for this URL?
            for (const auto& [tid, task] : tasks_) {
                if (task) {
                    const auto& rec = task->get_record();
                    if ((rec.status == "downloading" || rec.status == "queued" || rec.status == "connecting") && rec.source_url == url) {
                        // Check if active download has generic fallback name and incoming has a real filename
                        bool existing_is_dummy = (rec.filename.rfind("download_", 0) == 0 || rec.filename.ends_with(".bin"));
                        if (!filename.empty() && existing_is_dummy && !filename.ends_with(".bin") && filename.find('.') != std::string::npos) {
                            std::string decoded = url_decode(filename);
                            AppSettings s = db_->get_settings();
                            std::string new_dir = suggest_subfolder_for_file(decoded, s.default_download_dir);
                            task->update_destination(decoded, new_dir);
                            auto updated_rec = rec;
                            updated_rec.filename = decoded;
                            updated_rec.destination_dir = new_dir;
                            db_->save_download(updated_rec);
                            std::cout << "[UDM] Upgraded active download filename to real name: " << decoded << " -> " << new_dir << std::endl;
                            return tid;
                        }

                        std::cout << "[UDM] Active download already in progress for URL: " << url << " (ID: " << tid << ")" << std::endl;
                        if (duplicate_cb_) {
                            duplicate_cb_(tid, rec, "already_downloading");
                        }
                        return tid;
                    }
                }
            }

            // 2. Was this URL already in database?
            auto existing = db_->find_download_by_url(url);
            if (existing) {
                if (existing->status == "completed") {
                    std::string full_path = existing->destination_dir + "/" + existing->filename;
                    std::error_code ec;
                    if (std::filesystem::exists(full_path, ec)) {
                        std::cout << "[UDM] URL already completed on disk: " << full_path << " (ID: " << existing->id << ")" << std::endl;
                        if (duplicate_cb_) {
                            duplicate_cb_(existing->id, *existing, "already_completed");
                        }
                        return existing->id;
                    }
                } else if (existing->status == "downloading" || existing->status == "connecting") {
                    std::cout << "[UDM] URL already in progress: " << existing->id << std::endl;
                    if (duplicate_cb_) {
                        duplicate_cb_(existing->id, *existing, "already_downloading");
                    }
                    return existing->id;
                } else if (existing->status == "queued" || existing->status == "paused" || existing->status == "error") {
                    std::cout << "[UDM] Re-triggering dialog for existing " << existing->status << " download: " << existing->id << std::endl;
                    cb_to_fire = new_download_request_cb_;
                    rec_id = existing->id;
                    rec_url = existing->source_url;
                    rec_filename = existing->filename;
                    rec_dest_dir = existing->destination_dir;

                    auto it_t = tasks_.find(existing->id);
                    if (it_t != tasks_.end() && it_t->second) {
                        it_t->second->async_probe();
                    } else {
                        auto task = std::make_shared<DownloadTask>(*existing, db_, adapters_, cookies, user_agent, referer);
                        tasks_[existing->id] = task;
                        task->async_probe();
                    }
                    goto fire_callback;
                }
            }
        }

        // 10-Second Debounce Window for identical requests
        auto now = std::chrono::steady_clock::now();
        auto it = recent_urls_.find(url);
        if (it != recent_urls_.end() && !force_new) {
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - it->second).count();
            if (elapsed < 10) {
                for (const auto& [tid, task] : tasks_) {
                    if (task && task->get_record().source_url == url) {
                        auto rec = task->get_record();
                        bool existing_is_dummy = (rec.filename.rfind("download_", 0) == 0 || rec.filename.ends_with(".bin"));
                        if (!filename.empty() && existing_is_dummy && !filename.ends_with(".bin") && filename.find('.') != std::string::npos) {
                            std::string decoded = url_decode(filename);
                            AppSettings s = db_->get_settings();
                            std::string new_dir = suggest_subfolder_for_file(decoded, s.default_download_dir);
                            task->update_destination(decoded, new_dir);
                            auto updated_rec = rec;
                            updated_rec.filename = decoded;
                            updated_rec.destination_dir = new_dir;
                            db_->save_download(updated_rec);
                            std::cout << "[UDM] Upgraded debounced download filename to real name: " << decoded << " -> " << new_dir << std::endl;
                        }
                        return tid;
                    }
                }
            }
        }
        recent_urls_[url] = now;

        AppSettings settings = db_->get_settings();
        std::string final_name = filename.empty() ? clean_filename_from_url(url) : url_decode(filename);
        if (final_name.find('.') == std::string::npos) {
            std::string lower_u = url;
            for (auto& c : lower_u) c = std::tolower(c);
            if (lower_u.find("mime=audio") != std::string::npos || lower_u.find("mime%2faudio") != std::string::npos) {
                final_name += ".m4a";
            } else if (lower_u.find("googlevideo") != std::string::npos || lower_u.find("youtube.com") != std::string::npos || lower_u.find("videoplayback") != std::string::npos || lower_u.find("mime=video") != std::string::npos) {
                final_name += ".mp4";
            }
        }
        std::string base_dir = (dest_dir.empty() || dest_dir == settings.default_download_dir) ? settings.default_download_dir : dest_dir;

        std::string final_dir = base_dir;
        if (settings.auto_suggest_folder || dest_dir.empty()) {
            final_dir = suggest_subfolder_for_file(final_name, base_dir);
        }

        DownloadRecord record;
        record.id = generate_id();
        record.source_url = url;
        record.filename = final_name;
        record.destination_dir = final_dir;
        record.total_size = total_size;
        record.status = "queued";
        record.cookies = cookies;
        record.user_agent = user_agent;
        record.referer = referer;

        auto t = std::time(nullptr);
        auto tm = *std::localtime(&t);
        std::ostringstream oss;
        oss << std::put_time(&tm, "%Y-%m-%d %H:%M:%S");
        record.created_at = oss.str();

        db_->save_download(record);

        // Prepare task; workers will start strictly when user presses "Start Download"
        auto task = std::make_shared<DownloadTask>(record, db_, adapters_, cookies, user_agent, referer);
        tasks_[record.id] = task;
        task->async_probe();

        std::cout << "[UDM] Registered download request: " << record.filename << " (" << total_size << " bytes) -> " << record.destination_dir << std::endl;

        cb_to_fire = new_download_request_cb_;
        rec_id = record.id;
        rec_url = record.source_url;
        rec_filename = record.filename;
        rec_dest_dir = record.destination_dir;
    }

fire_callback:
    // Rule 2: NEVER invoke UI callbacks while holding mutex_. Unlock first, then fire callback.
    {
        AppSettings cur_settings = db_->get_settings();
        if (cur_settings.auto_start_downloads) {
            std::cout << "[UDM] Auto-Start is ON: Starting download immediately without confirmation: " << rec_filename << " (" << rec_id << ")" << std::endl;
            commit_download(rec_id, rec_filename, rec_dest_dir);
            return rec_id;
        }
    }

    if (cb_to_fire) {
        cb_to_fire(rec_id, rec_url, rec_filename, rec_dest_dir);
    } else {
        // If no UI dialog callback is registered (e.g. headless tests), commit & start automatically
        commit_download(rec_id, rec_filename, rec_dest_dir);
    }

    return rec_id;
}

void Orchestrator::commit_download(const std::string& id, const std::string& filename, const std::string& dest_dir) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = tasks_.find(id);
    if (it != tasks_.end()) {
        auto& task = it->second;
        auto rec = task->get_record();
        if (!filename.empty()) rec.filename = filename;
        if (!dest_dir.empty()) rec.destination_dir = dest_dir;
        task->update_destination(rec.filename, rec.destination_dir);
        rec.status = "downloading";
        db_->save_download(rec);

        if (!task->is_running()) {
            task->start([this](const DownloadRecord& r, const std::vector<StreamSegment>& segs) {
                ProgressCallback cb;
                {
                    std::lock_guard<std::recursive_mutex> lk(mutex_);
                    cb = global_callback_;
                }
                if (cb) {
                    cb(r, segs);
                }
            });
            std::cout << "[UDM] Started accelerated download for: " << rec.filename << " (" << rec.total_size << " bytes)" << std::endl;
        }
    }
}

bool Orchestrator::is_own_download_file(const std::string& id, const std::string& filepath) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = tasks_.find(id);
    if (it != tasks_.end()) {
        const auto& rec = it->second->get_record();
        std::string own_path = rec.destination_dir + "/" + rec.filename;
        if (own_path == filepath) {
            return true;
        }
        std::error_code ec;
        if (std::filesystem::exists(filepath, ec) && std::filesystem::exists(own_path, ec)) {
            if (std::filesystem::equivalent(filepath, own_path, ec)) {
                return true;
            }
        }
    }
    return false;
}

void Orchestrator::download_later(const std::string& id, const std::string& filename, const std::string& dest_dir) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = tasks_.find(id);
    if (it != tasks_.end()) {
        auto& task = it->second;
        task->pause();
        auto rec = task->get_record();
        if (!filename.empty()) rec.filename = filename;
        if (!dest_dir.empty()) rec.destination_dir = dest_dir;
        task->update_destination(rec.filename, rec.destination_dir);
        rec.status = "paused";
        rec.speed_bps = 0;
        int64_t dl = task->get_downloaded_size();
        int64_t tot = task->get_total_size();
        if (tot > 0) rec.total_size = tot;
        rec.downloaded_size = dl;
        rec.progress = (rec.total_size > 0) ? ((double)dl / rec.total_size * 100.0) : 0.0;
        db_->save_download(rec);
        db_->update_progress(rec.id, rec.downloaded_size, rec.total_size, rec.progress, 0, "paused");
    }
}

void Orchestrator::discard_download(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = tasks_.find(id);
    if (it != tasks_.end()) {
        it->second->cancel();
        std::string full_path = it->second->get_record().destination_dir + "/" + it->second->get_record().filename;
        tasks_.erase(it);
        try {
            std::error_code ec;
            std::filesystem::remove(full_path, ec);
        } catch (...) {}
    }
    db_->delete_download(id, true);
}

std::shared_ptr<DownloadTask> Orchestrator::get_task(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = tasks_.find(id);
    if (it != tasks_.end()) {
        return it->second;
    }
    return nullptr;
}

bool Orchestrator::write_stream_chunk(const std::string& id, const char* data, size_t size, int64_t offset, bool is_eof, int64_t total_size) {
    std::shared_ptr<DownloadTask> task;
    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        auto it = tasks_.find(id);
        if (it != tasks_.end()) {
            task = it->second;
        }
    }
    if (task) {
        return task->write_stream_chunk(data, size, offset, is_eof, total_size);
    }
    return false;
}

void Orchestrator::pause_download(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (torrent_engine_ && torrent_engine_->has_torrent(id)) {
        torrent_engine_->pause(id);
        return;
    }
    auto it = tasks_.find(id);
    if (it != tasks_.end()) {
        it->second->pause();
    } else {
        auto dls = db_->get_all_downloads();
        for (const auto& d : dls) {
            if (d.id == id) {
                db_->update_progress(id, d.downloaded_size, d.total_size, d.progress, 0, "paused");
                break;
            }
        }
    }
}

void Orchestrator::resume_download(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (torrent_engine_ && torrent_engine_->has_torrent(id)) {
        torrent_engine_->resume(id);
        return;
    }
    auto it = tasks_.find(id);
    if (it == tasks_.end()) {
        auto dls = db_->get_all_downloads();
        for (const auto& d : dls) {
            if (d.id == id) {
                auto task = std::make_shared<DownloadTask>(d, db_, adapters_, d.cookies, d.user_agent, d.referer);
                tasks_[id] = task;
                it = tasks_.find(id);
                break;
            }
        }
    }
    if (it != tasks_.end()) {
        it->second->start([this](const DownloadRecord& rec, const std::vector<StreamSegment>& segs) {
            if (global_callback_) {
                global_callback_(rec, segs);
            }
        });
    }
}

void Orchestrator::restart_download(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = tasks_.find(id);
    if (it != tasks_.end()) {
        it->second->cancel();
        tasks_.erase(it);
    }
    auto dls = db_->get_all_downloads();
    for (const auto& d : dls) {
        if (d.id == id) {
            std::string full_path = d.destination_dir + "/" + d.filename;
            std::error_code ec;
            std::filesystem::remove(full_path, ec);
            db_->delete_segments(id);
            db_->update_progress(id, 0, d.total_size, 0.0, 0, "queued");
            resume_download(id);
            break;
        }
    }
}

void Orchestrator::pause_all() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (torrent_engine_) {
        torrent_engine_->pause_all();
    }
    for (auto& [id, task] : tasks_) {
        task->pause();
    }
    auto dls = db_->get_all_downloads();
    for (const auto& d : dls) {
        if (d.status == "downloading" || d.status == "connecting") {
            db_->update_progress(d.id, d.downloaded_size, d.total_size, d.progress, 0, "paused");
        }
    }
}

void Orchestrator::resume_all() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (torrent_engine_) {
        torrent_engine_->resume_all();
    }
    auto dls = db_->get_all_downloads();
    for (const auto& d : dls) {
        if (d.status != "completed") {
            auto it = tasks_.find(d.id);
            if (it == tasks_.end()) {
                auto task = std::make_shared<DownloadTask>(d, db_, adapters_, d.cookies, d.user_agent, d.referer);
                tasks_[d.id] = task;
                it = tasks_.find(d.id);
            }
            if (it != tasks_.end()) {
                it->second->start([this](const DownloadRecord& rec, const std::vector<StreamSegment>& segs) {
                    if (global_callback_) {
                        global_callback_(rec, segs);
                    }
                });
            }
        }
    }
}

bool Orchestrator::delete_download(const std::string& id, bool delete_file) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (torrent_engine_ && torrent_engine_->has_torrent(id)) {
        torrent_engine_->remove(id, delete_file);
        return db_->delete_download(id, delete_file);
    }
    auto it = tasks_.find(id);
    if (it != tasks_.end()) {
        it->second->cancel();
        tasks_.erase(it);
    }
    return db_->delete_download(id, delete_file);
}

void Orchestrator::delete_completed() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto list = db_->get_all_downloads();
    for (const auto& dl : list) {
        if (dl.status == "completed") {
            auto it = tasks_.find(dl.id);
            if (it != tasks_.end()) {
                it->second->cancel();
                tasks_.erase(it);
            }
            db_->delete_download(dl.id, false);
        }
    }
}

bool Orchestrator::move_download(const std::string& id, const std::string& new_dir) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return db_->update_destination(id, new_dir);
}

std::vector<DownloadRecord> Orchestrator::get_all_downloads() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto list = db_->get_all_downloads();
    for (auto& r : list) {
        auto it = tasks_.find(r.id);
        if (it != tasks_.end()) {
            auto live = it->second->get_record();
            r.progress = live.progress;
            r.downloaded_size = live.downloaded_size;
            r.speed_bps = live.speed_bps;
            r.status = live.status;
            r.eta = live.eta;
        }

        // Live Auto-heal: If download reached 100% of expected bytes and file exists on disk, resolve to completed
        if (r.status != "completed" && r.status != "paused" && r.status != "error" && r.total_size > 0 && r.downloaded_size >= r.total_size) {
            std::string path = r.destination_dir + "/" + r.filename;
            std::error_code ec;
            auto sz = std::filesystem::file_size(path, ec);
            if (!ec && sz >= static_cast<uintmax_t>(r.total_size)) {
                r.status = "completed";
                r.progress = 100.0;
                r.speed_bps = 0;
                r.eta = "00:00:00";
                db_->update_progress(r.id, r.total_size, r.total_size, 100.0, 0, "completed");
                if (it != tasks_.end()) {
                    it->second->cancel();
                    tasks_.erase(it);
                }
            }
        }
    }
    return list;
}

std::vector<StreamSegment> Orchestrator::get_task_segments(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (torrent_engine_ && torrent_engine_->has_torrent(id)) {
        return torrent_engine_->get_segments(id);
    }
    auto it = tasks_.find(id);
    if (it != tasks_.end()) {
        return it->second->get_segments();
    }
    return {};
}

AppSettings Orchestrator::get_settings() {
    return db_->get_settings();
}

void Orchestrator::save_settings(const AppSettings& settings) {
    db_->save_settings(settings);
    ensure_category_folders(settings.default_download_dir);
}

void Orchestrator::add_bypassed_url(const std::string& url) {
    if (url.empty()) return;
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto now = std::chrono::steady_clock::now();
    bypassed_urls_[url] = now;
    std::string clean = url.substr(0, url.find_first_of("?#"));
    if (!clean.empty() && clean != url) {
        bypassed_urls_[clean] = now;
    }
}

bool Orchestrator::is_url_bypassed(const std::string& url) const {
    if (url.empty()) return false;
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto now = std::chrono::steady_clock::now();
    auto it = bypassed_urls_.find(url);
    if (it != bypassed_urls_.end()) {
        if (std::chrono::duration_cast<std::chrono::seconds>(now - it->second).count() < 60) {
            return true;
        }
    }
    std::string clean = url.substr(0, url.find_first_of("?#"));
    auto it2 = bypassed_urls_.find(clean);
    if (it2 != bypassed_urls_.end()) {
        if (std::chrono::duration_cast<std::chrono::seconds>(now - it2->second).count() < 60) {
            return true;
        }
    }
    return false;
}

std::vector<std::string> Orchestrator::get_bypassed_urls() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto now = std::chrono::steady_clock::now();
    std::vector<std::string> res;
    for (const auto& [u, t] : bypassed_urls_) {
        if (std::chrono::duration_cast<std::chrono::seconds>(now - t).count() < 60) {
            res.push_back(u);
        }
    }
    return res;
}

} // namespace turbobond
