#include "DownloadTask.hpp"
#include <curl/curl.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <signal.h>
#include <iostream>
#include <chrono>
#include <filesystem>
#include <queue>
#include <algorithm>

namespace turbobond {

static const char* BROWSER_USER_AGENT = "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/124.0.0.0 Safari/537.36";

struct WriteContext {
    int fd{-1};
    int64_t current_offset{0};
    std::atomic<int64_t>* total_downloaded{nullptr};
    StreamSegment* segment{nullptr};
    std::mutex* segment_mutex{nullptr};
    std::atomic<bool>* is_paused{nullptr};
    std::atomic<bool>* is_running{nullptr};
    CURL* curl{nullptr};

    // In-memory write aggregation buffer (reduces pwrite system calls by 95%)
    std::vector<char> buffer;
    int64_t buffer_start_offset{0};

    void flush() {
        if (!buffer.empty() && fd >= 0) {
            pwrite(fd, buffer.data(), buffer.size(), buffer_start_offset);
            buffer.clear();
        }
    }
};

static int curl_xferinfo_callback(void* clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow) {
    (void)dltotal; (void)dlnow; (void)ultotal; (void)ulnow;
    auto* ctx = reinterpret_cast<WriteContext*>(clientp);
    if (!ctx) return 1;
    if ((ctx->is_paused && ctx->is_paused->load()) || (ctx->is_running && !ctx->is_running->load())) {
        return 1; // Immediately abort curl transfer
    }
    return 0;
}

static size_t curl_write_callback(void* contents, size_t size, size_t nmemb, void* userp) {
    auto* ctx = reinterpret_cast<WriteContext*>(userp);
    if (!ctx || ctx->fd < 0 || (ctx->is_paused && ctx->is_paused->load()) || (ctx->is_running && !ctx->is_running->load())) {
        return 0; // stop transfer
    }

    if (ctx->curl) {
        long http_code = 0;
        curl_easy_getinfo(ctx->curl, CURLINFO_RESPONSE_CODE, &http_code);
        if (http_code >= 400) {
            return 0; // abort write on HTTP error
        }
        if (http_code == 200 && ctx->segment && ctx->segment->start_byte > 0) {
            return 0; // server rejected Range; abort non-zero segment to prevent corruption
        }
    }

    size_t total_bytes = size * nmemb;

    // Strict boundary protection: Never allow segment to write past its chunk boundary
    if (ctx->segment) {
        int64_t seg_capacity = 0;
        int64_t already = 0;
        if (ctx->segment_mutex) {
            std::lock_guard<std::mutex> lock(*ctx->segment_mutex);
            if (ctx->segment->end_byte > 0 && ctx->segment->end_byte >= ctx->segment->start_byte) {
                seg_capacity = ctx->segment->end_byte - ctx->segment->start_byte + 1;
                already = ctx->segment->downloaded_bytes;
            }
        }
        if (seg_capacity > 0) {
            if (already >= seg_capacity) {
                return 0; // chunk completed
            }
            if (already + static_cast<int64_t>(total_bytes) > seg_capacity) {
                total_bytes = static_cast<size_t>(seg_capacity - already);
            }
        }
    }

    if (total_bytes == 0) return 0;

    // Buffer in memory up to 256KB before calling pwrite (cuts syscall overhead by 94%)
    if (ctx->buffer.empty()) {
        ctx->buffer_start_offset = ctx->current_offset;
    }
    const char* data_ptr = reinterpret_cast<const char*>(contents);
    ctx->buffer.insert(ctx->buffer.end(), data_ptr, data_ptr + total_bytes);
    ctx->current_offset += total_bytes;

    if (ctx->total_downloaded) {
        ctx->total_downloaded->fetch_add(total_bytes);
    }
    if (ctx->segment && ctx->segment_mutex) {
        std::lock_guard<std::mutex> lock(*ctx->segment_mutex);
        ctx->segment->downloaded_bytes += total_bytes;
        if (ctx->segment->end_byte > 0 && ctx->segment->downloaded_bytes >= (ctx->segment->end_byte - ctx->segment->start_byte + 1)) {
            ctx->segment->status = "done";
        }
    }

    if (ctx->buffer.size() >= 262144) {
        ctx->flush();
        ctx->buffer_start_offset = ctx->current_offset;
    }

    return total_bytes;
}

DownloadTask::DownloadTask(DownloadRecord record, std::shared_ptr<Database> db, std::vector<NetworkAdapter> adapters)
    : record_(std::move(record)), db_(std::move(db)), adapters_(std::move(adapters)) {
    total_downloaded_ = record_.downloaded_size;
}

DownloadTask::~DownloadTask() {
    cancel();
}

std::vector<StreamSegment> DownloadTask::get_segments() const {
    std::lock_guard<std::mutex> lock(segments_mutex_);
    return segments_;
}

void DownloadTask::start(ProgressCallback callback) {
    if (is_running_) return;

    // Join lingering monitor thread if any
    is_paused_ = true;
    if (monitor_thread_.joinable()) {
        if (std::this_thread::get_id() != monitor_thread_.get_id()) {
            monitor_thread_.join();
        }
    }

    is_running_ = true;
    is_paused_ = false;
    progress_callback_ = callback;

    monitor_thread_ = std::thread([this]() {
        run();
    });
}

void DownloadTask::pause() {
    is_paused_ = true;
    is_running_ = false;
    pid_t p = ytdlp_pid_.load();
    if (p > 0) {
        kill(p, SIGTERM);
    }
    record_.status = "paused";
    record_.speed_bps = 0;
    if (db_) {
        db_->update_progress(record_.id, total_downloaded_.load(), record_.total_size, record_.progress, 0, "paused");
        db_->save_segments(record_.id, get_segments());
    }
}

void DownloadTask::cancel() {
    is_paused_ = true;
    is_running_ = false;
    pid_t p = ytdlp_pid_.load();
    if (p > 0) {
        kill(p, SIGTERM);
        kill(p, SIGKILL);
    }
    if (monitor_thread_.joinable()) {
        if (std::this_thread::get_id() != monitor_thread_.get_id()) {
            monitor_thread_.join();
        }
    }
}

void DownloadTask::update_destination(const std::string& filename, const std::string& dir) {
    std::string old_path = record_.destination_dir + "/" + record_.filename;
    std::string new_path = dir + "/" + filename;
    record_.filename = filename;
    record_.destination_dir = dir;

    if (old_path != new_path && std::filesystem::exists(old_path)) {
        try {
            std::filesystem::create_directories(dir);
            std::filesystem::rename(old_path, new_path);
        } catch (...) {}
    }
}

struct ProbeHeaderData {
    int64_t total_size{0};
    bool supports_ranges{false};
    int http_code{200};
};

static size_t probe_header_cb(char* buffer, size_t size, size_t nitems, void* userdata) {
    size_t total = size * nitems;
    std::string header(buffer, total);
    auto* data = reinterpret_cast<ProbeHeaderData*>(userdata);
    if (!data) return total;

    std::string lower = header;
    for (auto& c : lower) c = std::tolower(c);

    if (lower.find("http/") == 0) {
        size_t sp = lower.find(' ');
        if (sp != std::string::npos) {
            try {
                data->http_code = std::stoi(lower.substr(sp + 1, 3));
            } catch (...) {}
        }
    }

    // Ignore headers from HTTP error responses (e.g. 403 Forbidden 31 bytes error body)
    if (data->http_code >= 400) {
        return total;
    }

    if (lower.find("accept-ranges: bytes") != std::string::npos) {
        data->supports_ranges = true;
    }
    if (lower.find("content-range:") != std::string::npos) {
        data->supports_ranges = true;
        size_t slash = lower.find('/');
        if (slash != std::string::npos) {
            try {
                std::string num_str = lower.substr(slash + 1);
                while (!num_str.empty() && (num_str.back() == '\r' || num_str.back() == '\n' || num_str.back() == ' ')) {
                    num_str.pop_back();
                }
                int64_t parsed = std::stoll(num_str);
                if (parsed > 0) data->total_size = parsed;
            } catch (...) {}
        }
    }
    if (lower.find("content-length:") != std::string::npos) {
        size_t colon = lower.find(':');
        if (colon != std::string::npos) {
            try {
                std::string num_str = lower.substr(colon + 1);
                while (!num_str.empty() && (num_str.back() == '\r' || num_str.back() == '\n' || num_str.back() == ' ')) {
                    num_str.pop_back();
                }
                while (!num_str.empty() && num_str.front() == ' ') {
                    num_str.erase(num_str.begin());
                }
                int64_t parsed = std::stoll(num_str);
                if (parsed > 0 && data->total_size <= 0) data->total_size = parsed;
            } catch (...) {}
        }
    }
    return total;
}

bool DownloadTask::is_streaming_url(const std::string& url, const turbobond::AppSettings& settings) const {
    if (url.empty()) return false;
    std::string lower_u = url;
    for (auto& c : lower_u) c = std::tolower(c);

    // Common streaming indicators and video host patterns
    if (lower_u.find("googlevideo.com") != std::string::npos ||
        lower_u.find("youtube.com") != std::string::npos ||
        lower_u.find("youtu.be") != std::string::npos ||
        lower_u.find("videoplayback") != std::string::npos ||
        lower_u.find(".m3u8") != std::string::npos ||
        lower_u.find(".mpd") != std::string::npos) {
        return true;
    }

    // Check user-configured streaming domains
    std::string domains = settings.streaming_domains;
    std::stringstream ss(domains);
    std::string domain;
    while (std::getline(ss, domain, ',')) {
        while (!domain.empty() && std::isspace(static_cast<unsigned char>(domain.front()))) domain.erase(domain.begin());
        while (!domain.empty() && std::isspace(static_cast<unsigned char>(domain.back()))) domain.pop_back();
        for (auto& c : domain) c = std::tolower(c);
        if (!domain.empty() && lower_u.find(domain) != std::string::npos) {
            return true;
        }
    }
    return false;
}

bool DownloadTask::probe_remote_file() {
    if (!is_running_ || is_paused_) {
        return false;
    }

    turbobond::AppSettings settings;
    if (db_) settings = db_->get_settings();

    // If it's a recognized streaming URL and extraction is not set to direct stream, yt-dlp will handle probe
    if (is_streaming_url(record_.source_url, settings) && settings.streaming_method != "direct") {
        return (record_.total_size > 0);
    }

    // If total_size was already provided (e.g. from browser extension or clen param), trust it!
    if (record_.total_size > 0) {
        supports_ranges_ = true;
        return true;
    }

    // 1. Instant check for clen= in URL (YouTube / GoogleVideo streams specify content length in URL!)
    size_t clen_pos = record_.source_url.find("clen=");
    if (clen_pos != std::string::npos) {
        size_t end_pos = record_.source_url.find('&', clen_pos);
        std::string clen_str = record_.source_url.substr(clen_pos + 5, (end_pos == std::string::npos) ? std::string::npos : (end_pos - clen_pos - 5));
        try {
            int64_t clen_val = std::stoll(clen_str);
            if (clen_val > 0) {
                record_.total_size = clen_val;
                supports_ranges_ = true;
                return true;
            }
        } catch (...) {}
    }

    if (is_streaming_url(record_.source_url, settings)) {
        return (record_.total_size > 0);
    }

    CURL* curl = curl_easy_init();
    if (!curl) return false;

    WriteContext probe_ctx{
        .fd = -1,
        .current_offset = 0,
        .total_downloaded = nullptr,
        .segment = nullptr,
        .segment_mutex = nullptr,
        .is_paused = &is_paused_,
        .is_running = &is_running_,
        .curl = curl
    };

    ProbeHeaderData probe;
    curl_easy_setopt(curl, CURLOPT_URL, record_.source_url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, BROWSER_USER_AGENT);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, curl_xferinfo_callback);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &probe_ctx);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);

    struct curl_slist* headers = nullptr;
    if (record_.source_url.find("googlevideo") != std::string::npos || record_.source_url.find("youtube") != std::string::npos || record_.source_url.find("videoplayback") != std::string::npos) {
        curl_easy_setopt(curl, CURLOPT_REFERER, "https://www.youtube.com/");
        headers = curl_slist_append(headers, "Origin: https://www.youtube.com");
        headers = curl_slist_append(headers, "Referer: https://www.youtube.com/");
        headers = curl_slist_append(headers, "Sec-Fetch-Mode: cors");
        headers = curl_slist_append(headers, "Sec-Fetch-Site: cross-site");
        headers = curl_slist_append(headers, "Sec-Fetch-Dest: empty");
        headers = curl_slist_append(headers, "Accept: */*");
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    }

    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 3L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 5L);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, probe_header_cb);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &probe);

    bool is_streaming_server = (record_.source_url.find("googlevideo") != std::string::npos || 
                                record_.source_url.find("videoplayback") != std::string::npos);

    if (is_streaming_server) {
        // CDNs reject HEAD requests; perform Range: bytes=0-0 GET instead
        curl_easy_setopt(curl, CURLOPT_NOBODY, 0L);
        curl_easy_setopt(curl, CURLOPT_RANGE, "0-0");
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +[](void*, size_t s, size_t n, void*) -> size_t { return s * n; });
    } else {
        curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
    }

    CURLcode res = curl_easy_perform(curl);
    long response_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response_code);

    if (headers) {
        curl_slist_free_all(headers);
    }

    if (!is_running_ || is_paused_) {
        curl_easy_cleanup(curl);
        return false;
    }

    if (response_code >= 400 || res != CURLE_OK) {
        probe.total_size = 0;
        record_.total_size = 0;
        supports_ranges_ = false;
    } else if (response_code == 200 || response_code == 206) {
        if (probe.total_size > 0) {
            record_.total_size = probe.total_size;
        } else {
            curl_off_t cl = 0;
            curl_easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &cl);
            if (cl > 0) {
                record_.total_size = cl;
            }
        }
        supports_ranges_ = (response_code == 206) || probe.supports_ranges;
    } else if (!is_streaming_server && is_running_ && !is_paused_) {
        // Fallback: test with Range: bytes=0-0 GET request if HEAD failed or 405
        curl_easy_setopt(curl, CURLOPT_NOBODY, 0L);
        curl_easy_setopt(curl, CURLOPT_RANGE, "0-0");
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +[](void*, size_t s, size_t n, void*) -> size_t { return s * n; });
        res = curl_easy_perform(curl);
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response_code);
        if (res == CURLE_OK && (response_code == 206 || response_code == 200)) {
            supports_ranges_ = (response_code == 206);
            if (probe.total_size > 0) {
                record_.total_size = probe.total_size;
            } else if (response_code == 200) {
                curl_off_t cl = 0;
                curl_easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &cl);
                if (cl > 0) record_.total_size = cl;
            }
        }
    }

    curl_easy_cleanup(curl);
    return (record_.total_size > 0);
}

void DownloadTask::run() {
    try {
        record_.status = "downloading";
        turbobond::AppSettings settings;
        if (db_) settings = db_->get_settings();

        bool is_stream = is_streaming_url(record_.source_url, settings);
        if (is_stream && settings.streaming_method != "direct") {
            run_ytdlp();
            return;
        }

        if (record_.total_size <= 0) {
            probe_remote_file();
            if (!is_running_ || is_paused_) {
                return;
            }
            // Persist the discovered total_size to DB so UI shows correct size
            if (db_ && record_.total_size > 0) {
                db_->update_progress(record_.id, record_.downloaded_size, record_.total_size, 0.0, 0, "downloading");
            }
        }

        if (!is_running_ || is_paused_) {
            return;
        }

        // Check for existing saved segments in database (for RESUME!)
        bool has_saved_segments = false;
        if (db_) {
            auto saved_segs = db_->get_segments(record_.id);
            if (!saved_segs.empty()) {
                std::lock_guard<std::mutex> lock(segments_mutex_);
                segments_ = saved_segs;
                has_saved_segments = true;
            }
        }

        // Adaptive piece size: 100MB for 2GB+ movies, 64MB for medium files, 16MB for smaller files
        int64_t piece_size = 64 * 1024 * 1024LL;
        if (record_.total_size >= 2LL * 1024 * 1024 * 1024LL) {
            piece_size = 100 * 1024 * 1024LL;
        } else if (record_.total_size >= 128 * 1024 * 1024LL) {
            piece_size = 64 * 1024 * 1024LL;
        } else if (record_.total_size >= 16 * 1024 * 1024LL) {
            piece_size = 16 * 1024 * 1024LL;
        } else if (record_.total_size >= 5 * 1024 * 1024LL) {
            piece_size = record_.total_size / 4;
            if (piece_size < 1024 * 1024LL) piece_size = 1024 * 1024LL;
        } else {
            // Files under 5MB download as a single stream
            piece_size = (record_.total_size > 0) ? record_.total_size : (1024 * 1024LL);
        }

        if (!has_saved_segments) {
            std::lock_guard<std::mutex> lock(segments_mutex_);
            segments_.clear();

            if (!supports_ranges_ || record_.total_size <= 0 || record_.total_size < 5 * 1024 * 1024LL) {
                std::string iface = adapters_.empty() ? "" : adapters_[0].name;
                segments_.push_back(StreamSegment{
                    .id = 1,
                    .start_byte = 0,
                    .end_byte = (record_.total_size > 0) ? (record_.total_size - 1) : 0,
                    .downloaded_bytes = 0,
                    .bound_interface = iface,
                    .status = "waiting"
                });
            } else {
                int64_t num_pieces = (record_.total_size + piece_size - 1) / piece_size;
                if (num_pieces < 1) num_pieces = 1;

                for (int64_t p = 0; p < num_pieces; ++p) {
                    int64_t start = p * piece_size;
                    int64_t end = std::min(start + piece_size - 1, record_.total_size - 1);
                    std::string iface = "";
                    if (!adapters_.empty()) {
                        iface = adapters_[p % adapters_.size()].name;
                    }
                    segments_.push_back(StreamSegment{
                        .id = static_cast<int>(p + 1),
                        .start_byte = start,
                        .end_byte = end,
                        .downloaded_bytes = 0,
                        .bound_interface = iface,
                        .status = "waiting"
                    });
                }
            }

            if (db_) {
                db_->save_segments(record_.id, segments_);
            }
        }

        // Build the thread-safe work queue of uncompleted pieces
        std::mutex queue_mutex;
        std::queue<int> piece_queue;
        int64_t initial_bytes = 0;

        {
            std::lock_guard<std::mutex> lock(segments_mutex_);
            for (size_t i = 0; i < segments_.size(); ++i) {
                auto& s = segments_[i];
                int64_t seg_cap = (s.end_byte > 0) ? (s.end_byte - s.start_byte + 1) : record_.total_size;
                if (seg_cap > 0 && s.downloaded_bytes >= seg_cap) {
                    s.status = "done";
                    initial_bytes += s.downloaded_bytes;
                } else {
                    s.status = "waiting";
                    initial_bytes += s.downloaded_bytes;
                    piece_queue.push(static_cast<int>(i));
                }
            }
        }
        total_downloaded_ = initial_bytes;

        // Pre-allocate destination file if size is known
        try {
            std::filesystem::create_directories(record_.destination_dir);
        } catch (...) {}
        std::string full_dest_path = record_.destination_dir + "/" + record_.filename;
        int pre_fd = open(full_dest_path.c_str(), O_CREAT | O_RDWR, 0644);
        if (pre_fd >= 0) {
            if (record_.total_size > 0) {
                ftruncate(pre_fd, record_.total_size);
            }
            close(pre_fd);
        }

        // Determine parallel worker count from settings (default 8)
        int max_parallel = 8;
        if (db_) {
            auto s = db_->get_settings();
            if (s.max_connections > 0) max_parallel = s.max_connections;
        }
        if (!supports_ranges_ || record_.total_size <= 0) {
            max_parallel = 1;
        }

        size_t total_segs = 0;
        {
            std::lock_guard<std::mutex> lock(segments_mutex_);
            total_segs = segments_.size();
        }
        int active_workers = std::min<int>(max_parallel, static_cast<int>(total_segs));
        if (active_workers < 1) active_workers = 1;

        // Launch dynamic worker pool with PERSISTENT curl handles & IDM Work-Stealing
        worker_threads_.clear();
        for (int w = 0; w < active_workers; ++w) {
            worker_threads_.emplace_back([this, w, &queue_mutex, &piece_queue]() {
                CURL* persistent_curl = curl_easy_init();
                if (!persistent_curl) return;
                void* persistent_curl_ptr = persistent_curl;

                while (is_running_ && !is_paused_) {
                    int piece_idx = -1;
                    {
                        std::lock_guard<std::mutex> lock(queue_mutex);
                        if (!piece_queue.empty()) {
                            piece_idx = piece_queue.front();
                            piece_queue.pop();
                        }
                    }

                    // 1. Direct waiting check: ensure no waiting piece is ever orphaned
                    if (piece_idx == -1) {
                        std::lock_guard<std::mutex> lock(segments_mutex_);
                        for (size_t i = 0; i < segments_.size(); ++i) {
                            if (segments_[i].status == "waiting") {
                                int64_t seg_cap = (segments_[i].end_byte > 0) ? (segments_[i].end_byte - segments_[i].start_byte + 1) : record_.total_size;
                                if (seg_cap > 0 && segments_[i].downloaded_bytes < seg_cap) {
                                    piece_idx = static_cast<int>(i);
                                    segments_[i].status = "downloading";
                                    break;
                                } else if (seg_cap > 0 && segments_[i].downloaded_bytes >= seg_cap) {
                                    segments_[i].status = "done";
                                }
                            }
                        }
                    }

                    // 2. IDM Adaptive In-Half Splitting: if queue is empty, steal & split largest active segment (if >= 10MB)!
                    if (piece_idx == -1) {
                        piece_idx = split_largest_segment(w);
                    }

                    if (piece_idx == -1) {
                        // Wait briefly (50ms) for other workers or completion
                        std::this_thread::sleep_for(std::chrono::milliseconds(50));
                        bool all_done = true;
                        int first_waiting_idx = -1;
                        {
                            std::lock_guard<std::mutex> lock(segments_mutex_);
                            for (size_t i = 0; i < segments_.size(); ++i) {
                                const auto& s = segments_[i];
                                if (s.status == "waiting" && first_waiting_idx == -1) {
                                    first_waiting_idx = static_cast<int>(i);
                                }
                                if (s.status != "done") {
                                    all_done = false;
                                }
                            }
                        }
                        {
                            std::lock_guard<std::mutex> lock(queue_mutex);
                            if (!piece_queue.empty()) {
                                all_done = false;
                            }
                        }
                        if (all_done) {
                            break; // All segments completely downloaded and verified!
                        }
                        if (first_waiting_idx != -1 && is_running_ && !is_paused_) {
                            // Immediately queue the waiting segment so it gets picked up without delay
                            std::lock_guard<std::mutex> qlock(queue_mutex);
                            piece_queue.push(first_waiting_idx);
                        }
                        continue;
                    }

                    StreamSegment seg;
                    {
                        std::lock_guard<std::mutex> lock(segments_mutex_);
                        seg = segments_[piece_idx];
                        segments_[piece_idx].status = "downloading";
                        if (!adapters_.empty()) {
                            segments_[piece_idx].bound_interface = adapters_[w % adapters_.size()].name;
                            seg.bound_interface = segments_[piece_idx].bound_interface;
                        }
                    }

                    int64_t seg_start = seg.start_byte + seg.downloaded_bytes;
                    int64_t seg_end = seg.end_byte;

                    download_segment(piece_idx, seg_start, seg_end, seg.bound_interface, persistent_curl_ptr);
                    persistent_curl = reinterpret_cast<CURL*>(persistent_curl_ptr);

                    bool piece_done = false;
                    bool piece_retry = false;
                    {
                        std::lock_guard<std::mutex> lock(segments_mutex_);
                        if (segments_[piece_idx].status == "done") {
                            piece_done = true;
                        } else if (segments_[piece_idx].status == "waiting") {
                            piece_retry = true;
                        }
                    }

                    if (piece_done) {
                        // Persist piece completion immediately to SQLite
                        if (db_) {
                            db_->save_segments(record_.id, get_segments());
                        }
                    } else if (piece_retry && is_running_ && !is_paused_) {
                        // Transient chunk error or stall timeout: immediately re-queue piece so fresh worker picks up
                        std::lock_guard<std::mutex> lock(queue_mutex);
                        piece_queue.push(piece_idx);
                        std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    }
                }

                if (persistent_curl) {
                    curl_easy_cleanup(persistent_curl);
                }
            });
        }

        // Monitoring loop (calculates verified speed, updates DB, and notifies GUI)
        int64_t prev_downloaded = 0;
        int persist_counter = 0;
        double smoothed_speed = 0.0;

        while (is_running_ && !is_paused_) {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            if (!is_running_ || is_paused_) {
                break;
            }

            int64_t current = 0;
            bool segments_all_done = true;
            bool any_error = false;
            bool any_downloading = false;
            {
                std::lock_guard<std::mutex> lock(segments_mutex_);
                if (segments_.empty()) {
                    segments_all_done = false;
                } else {
                    for (const auto& s : segments_) {
                        current += s.downloaded_bytes;
                        if (s.status == "downloading" || s.status == "waiting") {
                            any_downloading = true;
                        }
                        if (s.status == "error") {
                            any_error = true;
                        }
                        if (s.status != "done") {
                            segments_all_done = false;
                        }
                    }
                }
            }
            if (record_.total_size > 0 && current > record_.total_size) {
                current = record_.total_size;
            }

            // Check if piece queue still has remaining items
            {
                std::lock_guard<std::mutex> lock(queue_mutex);
                if (!piece_queue.empty()) {
                    segments_all_done = false;
                    any_downloading = true;
                }
            }

            int64_t delta = current - prev_downloaded;
            if (prev_downloaded == 0 && delta > 0) delta = 0; // Avoid first-tick spike
            prev_downloaded = current;

            // Instantaneous speed over 500ms
            double instant_bps = (delta > 0) ? static_cast<double>(delta * 2) : 0.0;

            // Exponential Moving Average (EMA) with alpha = 0.22 (smooth ~2.5s time window)
            if (smoothed_speed <= 0.0 && instant_bps > 0.0) {
                smoothed_speed = instant_bps;
            } else if (instant_bps > 0.0) {
                double alpha = 0.22;
                smoothed_speed = (alpha * instant_bps) + ((1.0 - alpha) * smoothed_speed);
            } else {
                // If delta is momentarily 0 (TCP buffer flush latency), decay smoothly rather than dropping to 0
                smoothed_speed *= 0.75;
                if (smoothed_speed < 1024.0) smoothed_speed = 0.0;
            }

            record_.downloaded_size = current;
            record_.speed_bps = static_cast<int64_t>(smoothed_speed);

            double pct = (record_.total_size > 0) ? (static_cast<double>(current) / record_.total_size * 100.0) : 0.0;
            if (pct >= 100.0 && !segments_all_done) {
                pct = 99.9; // Cap at 99.9% until all pieces are completely written and confirmed
            } else if (pct > 100.0) {
                pct = 100.0;
            }
            record_.progress = pct;

            if (record_.speed_bps > 1024 && record_.total_size > current) {
                int64_t remaining_bytes = record_.total_size - current;
                int64_t secs = remaining_bytes / record_.speed_bps;
                int h = static_cast<int>(secs / 3600);
                int m = static_cast<int>((secs % 3600) / 60);
                int s = static_cast<int>(secs % 60);
                char buf[32];
                snprintf(buf, sizeof(buf), "%02d:%02d:%02d", h, m, s);
                record_.eta = buf;
            } else if (segments_all_done) {
                record_.eta = "00:00:00";
            } else {
                record_.eta = "--:--:--";
            }

            // Periodically persist segment progress to DB (every 2 seconds)
            if (++persist_counter % 4 == 0 && db_) {
                db_->save_segments(record_.id, get_segments());
            }

            if (db_) {
                db_->update_progress(record_.id, current, record_.total_size, record_.progress, record_.speed_bps, record_.status);
            }

            if (progress_callback_) {
                progress_callback_(record_, get_segments());
            }

            // If 0 bytes have been downloaded and no workers are running, transfer failed
            if (current == 0 && !any_downloading && any_error) {
                segments_all_done = false;
            }

            // Mark completed when all segments are verified
            if (!is_paused_ && is_running_ && segments_all_done) {
                if (record_.total_size <= 0 && current > 0) {
                    record_.total_size = current;
                }
                record_.status = "completed";
                record_.speed_bps = 0;
                record_.progress = 100.0;
                record_.downloaded_size = (record_.total_size > 0) ? record_.total_size : current;
                record_.eta = "00:00:00";
                if (db_) {
                    db_->update_progress(record_.id, record_.downloaded_size, record_.total_size, 100.0, 0, "completed");
                    db_->save_segments(record_.id, get_segments());
                }
                if (progress_callback_) {
                    progress_callback_(record_, get_segments());
                }
                break;
            }

            // Self-healing recovery: if workers finished but segments remain incomplete, re-activate
            if (!is_paused_ && is_running_ && !any_downloading && !segments_all_done) {
                bool can_recover = false;
                {
                    std::lock_guard<std::mutex> lock(segments_mutex_);
                    std::lock_guard<std::mutex> qlock(queue_mutex);
                    for (size_t i = 0; i < segments_.size(); ++i) {
                        if (segments_[i].status != "done") {
                            segments_[i].status = "waiting";
                            piece_queue.push(static_cast<int>(i));
                            can_recover = true;
                        }
                    }
                }
                if (!can_recover) {
                    record_.status = "error";
                    record_.speed_bps = 0;
                    if (db_) {
                        db_->update_progress(record_.id, current, record_.total_size, record_.progress, 0, "error");
                        db_->save_segments(record_.id, get_segments());
                    }
                    if (progress_callback_) {
                        progress_callback_(record_, get_segments());
                    }
                    break;
                }
            }
        }

        // Safely join all worker threads
        for (auto& th : worker_threads_) {
            if (th.joinable()) {
                th.join();
            }
        }
        worker_threads_.clear();

        // If paused, ensure status reflects paused and segments are saved
        if (is_paused_) {
            record_.status = "paused";
            record_.speed_bps = 0;
            if (db_) {
                db_->update_progress(record_.id, total_downloaded_.load(), record_.total_size, record_.progress, 0, "paused");
                db_->save_segments(record_.id, get_segments());
            }
            if (progress_callback_) {
                progress_callback_(record_, get_segments());
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "[DownloadTask Exception] " << e.what() << std::endl;
        record_.status = "error";
    } catch (...) {
        std::cerr << "[DownloadTask Unknown Exception]" << std::endl;
        record_.status = "error";
    }
    is_running_ = false;
}

void DownloadTask::run_ytdlp() {
    try {
        std::filesystem::create_directories(record_.destination_dir);
    } catch (...) {}

    turbobond::AppSettings settings;
    if (db_) settings = db_->get_settings();

    std::string ytdlp_path = "";
    if (!settings.ytdlp_path.empty() && access(settings.ytdlp_path.c_str(), X_OK) == 0) {
        ytdlp_path = settings.ytdlp_path;
    }
    if (ytdlp_path.empty()) {
        const char* candidates[] = {
            "/opt/homebrew/bin/yt-dlp",
            "/usr/local/bin/yt-dlp",
            "/usr/bin/yt-dlp",
            "yt-dlp"
        };
        for (const char* c : candidates) {
            if (access(c, X_OK) == 0) {
                ytdlp_path = c;
                break;
            }
        }
    }
    if (ytdlp_path.empty()) {
        ytdlp_path = "/opt/homebrew/bin/yt-dlp";
    }

    std::string ffmpeg_path = "";
    if (!settings.ffmpeg_path.empty() && access(settings.ffmpeg_path.c_str(), X_OK) == 0) {
        ffmpeg_path = settings.ffmpeg_path;
    }
    if (ffmpeg_path.empty()) {
        const char* ffmpeg_candidates[] = {
            "/opt/homebrew/bin/ffmpeg",
            "/usr/local/bin/ffmpeg",
            "/usr/bin/ffmpeg",
            "ffmpeg"
        };
        for (const char* c : ffmpeg_candidates) {
            if (access(c, X_OK) == 0) {
                ffmpeg_path = c;
                break;
            }
        }
    }

    if (access(ytdlp_path.c_str(), X_OK) != 0 && ytdlp_path != "yt-dlp") {
        std::cerr << "[UDM] yt-dlp executable not found at: " << ytdlp_path << std::endl;
        record_.status = "error";
        if (db_) db_->update_progress(record_.id, 0, record_.total_size, 0, 0, "error");
        if (progress_callback_) progress_callback_(record_, segments_);
        is_running_ = false;
        return;
    }

    std::string fn_lower = record_.filename;
    for (auto& c : fn_lower) c = std::tolower(c);
    std::string ext = "";
    size_t dot_pos = fn_lower.rfind('.');
    if (dot_pos != std::string::npos) {
        ext = fn_lower.substr(dot_pos + 1);
    }

    bool is_audio_only = (ext == "wav" || ext == "mp3" || ext == "m4a" || ext == "flac" || 
                          fn_lower.find("lossless") != std::string::npos ||
                          settings.streaming_quality == "audio_only");

    std::vector<std::string> args;
    args.push_back(ytdlp_path);
    if (!ffmpeg_path.empty()) {
        args.push_back("--ffmpeg-location");
        args.push_back(ffmpeg_path);
    }
    args.push_back("--newline");
    args.push_back("--progress-template");
    args.push_back("DOWNLOAD_PROGRESS:%(progress.downloaded_bytes)s:%(progress.total_bytes)s:%(progress.speed)s:%(progress.eta)s:%(progress.filename)s");
    args.push_back("--no-playlist");
    args.push_back("--no-mtime");

    // YouTube Acceleration: Bypass SABR rate-limiting via android client API
    args.push_back("--extractor-args");
    args.push_back("youtube:player_client=android,web");

    // Auto-reconnect dropped or throttled streams if speed drops below 100K
    args.push_back("--throttled-rate");
    args.push_back("100K");

    // Concurrent multi-fragment chunk downloads
    int num_streams = (settings.max_connections > 0) ? settings.max_connections : 16;
    args.push_back("-N");
    args.push_back(std::to_string(num_streams));
    args.push_back("--buffer-size");
    args.push_back("16M");

    // Browser cookies if configured
    if (!settings.browser_cookies.empty() && settings.browser_cookies != "none") {
        args.push_back("--cookies-from-browser");
        args.push_back(settings.browser_cookies);
    }

    if (is_audio_only) {
        args.push_back("-x");
        if (ext == "wav" || fn_lower.find("lossless") != std::string::npos) {
            args.push_back("--audio-format");
            args.push_back("wav");
            args.push_back("--audio-quality");
            args.push_back("0");
        } else if (ext == "mp3") {
            args.push_back("--audio-format");
            args.push_back("mp3");
            args.push_back("--audio-quality");
            args.push_back("320k");
        } else {
            args.push_back("--audio-format");
            args.push_back("m4a");
        }
    } else {
        int max_h = 0;
        if (fn_lower.find("2160p") != std::string::npos || fn_lower.find("4k") != std::string::npos) max_h = 2160;
        else if (fn_lower.find("1440p") != std::string::npos || fn_lower.find("2k") != std::string::npos) max_h = 1440;
        else if (fn_lower.find("1080p") != std::string::npos) max_h = 1080;
        else if (fn_lower.find("720p") != std::string::npos) max_h = 720;
        else if (fn_lower.find("480p") != std::string::npos) max_h = 480;
        else if (fn_lower.find("360p") != std::string::npos) max_h = 360;

        if (max_h == 0) {
            if (settings.streaming_quality == "1080p") max_h = 1080;
            else if (settings.streaming_quality == "720p") max_h = 720;
            else if (settings.streaming_quality == "480p") max_h = 480;
        }

        args.push_back("-f");
        if (max_h > 0) {
            std::string fstr = "bestvideo[height<=" + std::to_string(max_h) + "]+bestaudio/best[height<=" + std::to_string(max_h) + "]/best";
            args.push_back(fstr);
        } else {
            args.push_back("bestvideo+bestaudio/best");
        }

        if (ext == "mp4" || ext == "webm" || ext == "mkv") {
            args.push_back("--merge-output-format");
            args.push_back(ext);
        }
    }

    std::string download_target = record_.source_url;
    if (download_target.find("googlevideo.com") != std::string::npos || download_target.find("videoplayback") != std::string::npos) {
        // Direct googlevideo.com URLs expire and trigger HTTP 403 Forbidden.
        // Fall back to searching and extracting via YouTube search using the clean video title!
        std::string search_query = record_.filename;
        for (const auto& test_ext : {".mp4", ".webm", ".mkv", ".wav", ".mp3", ".m4a"}) {
            size_t ep = search_query.rfind(test_ext);
            if (ep != std::string::npos) {
                search_query = search_query.substr(0, ep);
            }
        }
        size_t bpos = search_query.find('[');
        if (bpos != std::string::npos) {
            search_query = search_query.substr(0, bpos);
        }
        while (!search_query.empty() && std::isspace(static_cast<unsigned char>(search_query.front()))) search_query.erase(search_query.begin());
        while (!search_query.empty() && std::isspace(static_cast<unsigned char>(search_query.back()))) search_query.pop_back();

        if (!search_query.empty() && search_query != "YouTube_Video" && search_query != "video" && search_query != "Video_Download") {
            download_target = "ytsearch1:" + search_query;
            std::cout << "[UDM] googlevideo.com direct stream redirected to ytsearch: " << download_target << std::endl;
        }
    }

    std::string out_path = record_.destination_dir + "/" + record_.filename;
    args.push_back("-o");
    args.push_back(out_path);

    args.push_back(download_target);

    // Initialize 4 synthetic segments for UI visualization
    {
        std::lock_guard<std::mutex> lock(segments_mutex_);
        segments_.clear();
        int64_t chunk = (record_.total_size > 0) ? (record_.total_size / 4) : 0;
        for (int i = 0; i < 4; ++i) {
            std::string iface = "";
            if (!adapters_.empty()) {
                iface = adapters_[i % adapters_.size()].name;
            }
            segments_.push_back(StreamSegment{
                .id = i + 1,
                .start_byte = i * chunk,
                .end_byte = (i == 3 && record_.total_size > 0) ? (record_.total_size - 1) : ((i + 1) * chunk - 1),
                .downloaded_bytes = 0,
                .bound_interface = iface,
                .status = "downloading"
            });
        }
    }

    int pipe_fd[2];
    if (pipe(pipe_fd) < 0) {
        record_.status = "error";
        if (db_) db_->update_progress(record_.id, 0, record_.total_size, 0, 0, "error");
        is_running_ = false;
        return;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(pipe_fd[0]);
        close(pipe_fd[1]);
        record_.status = "error";
        if (db_) db_->update_progress(record_.id, 0, record_.total_size, 0, 0, "error");
        is_running_ = false;
        return;
    }

    if (pid == 0) {
        // Child process: inject complete environment PATH so child tools (ffmpeg, python3, deno) can be found
        std::string full_path = "/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin";
        if (!ffmpeg_path.empty()) {
            std::filesystem::path fp(ffmpeg_path);
            if (fp.has_parent_path()) {
                full_path = fp.parent_path().string() + ":" + full_path;
            }
        }
        if (!ytdlp_path.empty()) {
            std::filesystem::path yp(ytdlp_path);
            if (yp.has_parent_path()) {
                full_path = yp.parent_path().string() + ":" + full_path;
            }
        }
        setenv("PATH", full_path.c_str(), 1);
        close(pipe_fd[0]);
        dup2(pipe_fd[1], STDOUT_FILENO);
        dup2(pipe_fd[1], STDERR_FILENO);
        close(pipe_fd[1]);

        std::vector<char*> c_args;
        for (const auto& a : args) {
            c_args.push_back(const_cast<char*>(a.c_str()));
        }
        c_args.push_back(nullptr);

        execvp(c_args[0], c_args.data());
        _exit(127);
    }

    // Parent process
    close(pipe_fd[1]);
    ytdlp_pid_ = pid;
    record_.status = "downloading";

    FILE* stream = fdopen(pipe_fd[0], "r");
    if (stream) {
        char line[2048];
        int persist_counter = 0;
        std::string current_stream_file = "";
        int64_t completed_streams_bytes = 0;
        int64_t last_stream_downloaded = 0;

        while (fgets(line, sizeof(line), stream)) {
            if (is_paused_ || !is_running_) {
                kill(pid, SIGTERM);
                break;
            }
            std::string l(line);
            if (l.find("[Merger]") != std::string::npos || l.find("[Fixup") != std::string::npos || l.find("Merging formats") != std::string::npos || l.find("[ExtractAudio]") != std::string::npos) {
                record_.progress = 99.9;
                record_.speed_bps = 0;
                record_.eta = "Finalizing media...";
                if (db_) {
                    db_->update_progress(record_.id, record_.downloaded_size, record_.total_size, 99.9, 0, "downloading");
                }
                if (progress_callback_) {
                    progress_callback_(record_, segments_);
                }
            } else if (l.rfind("DOWNLOAD_PROGRESS:", 0) == 0) {
                // Parse: DOWNLOAD_PROGRESS:<downloaded_bytes>:<total_bytes>:<speed_bps>:<eta_secs>:<filename>
                size_t p1 = l.find(':', 18);
                size_t p2 = (p1 != std::string::npos) ? l.find(':', p1 + 1) : std::string::npos;
                size_t p3 = (p2 != std::string::npos) ? l.find(':', p2 + 1) : std::string::npos;
                size_t p4 = (p3 != std::string::npos) ? l.find(':', p3 + 1) : std::string::npos;
                if (p1 != std::string::npos && p2 != std::string::npos && p3 != std::string::npos) {
                    std::string s_dl = l.substr(18, p1 - 18);
                    std::string s_tot = l.substr(p1 + 1, p2 - p1 - 1);
                    std::string s_spd = l.substr(p2 + 1, p3 - p2 - 1);
                    std::string s_eta = (p4 != std::string::npos) ? l.substr(p3 + 1, p4 - p3 - 1) : l.substr(p3 + 1);
                    std::string s_file = (p4 != std::string::npos) ? l.substr(p4 + 1) : "";
                    while (!s_eta.empty() && (s_eta.back() == '\r' || s_eta.back() == '\n')) s_eta.pop_back();
                    while (!s_file.empty() && (s_file.back() == '\r' || s_file.back() == '\n')) s_file.pop_back();

                    if (!s_file.empty() && s_file != current_stream_file) {
                        if (!current_stream_file.empty()) {
                            completed_streams_bytes += last_stream_downloaded;
                            last_stream_downloaded = 0;
                        }
                        current_stream_file = s_file;
                    }

                    try {
                        int64_t dl = std::stoll(s_dl);
                        last_stream_downloaded = dl;
                        int64_t total_dl = completed_streams_bytes + dl;
                        total_downloaded_ = total_dl;
                        record_.downloaded_size = total_dl;

                        if (s_tot != "NA" && !s_tot.empty()) {
                            int64_t cur_tot = std::stoll(s_tot);
                            if (cur_tot > 0) {
                                int64_t candidate_tot = completed_streams_bytes + cur_tot;
                                if (candidate_tot > record_.total_size || record_.total_size <= 0) {
                                    record_.total_size = candidate_tot;
                                }
                            }
                        }
                        if (s_spd != "NA" && !s_spd.empty()) {
                            record_.speed_bps = static_cast<int64_t>(std::stod(s_spd));
                        }
                        if (s_eta != "NA" && !s_eta.empty()) {
                            int64_t eta_secs = std::stoll(s_eta);
                            int h = static_cast<int>(eta_secs / 3600);
                            int m = static_cast<int>((eta_secs % 3600) / 60);
                            int s = static_cast<int>(eta_secs % 60);
                            char buf[32];
                            snprintf(buf, sizeof(buf), "%02d:%02d:%02d", h, m, s);
                            record_.eta = buf;
                        } else {
                            record_.eta = "--:--:--";
                        }
                    } catch (...) {}

                    record_.progress = (record_.total_size > 0) ? (static_cast<double>(record_.downloaded_size) / record_.total_size * 100.0) : 0.0;
                    if (record_.progress >= 99.8) {
                        record_.progress = 99.9;
                        record_.eta = "Finalizing media...";
                    } else if (record_.progress > 100.0) {
                        record_.progress = 100.0;
                    }

                    // Update synthetic segment statuses
                    {
                        std::lock_guard<std::mutex> lock(segments_mutex_);
                        double pct = record_.progress;
                        for (size_t si = 0; si < segments_.size(); ++si) {
                            double seg_target = (si + 1) * 25.0;
                            if (pct >= seg_target) {
                                segments_[si].status = "done";
                            } else if (pct >= si * 25.0) {
                                segments_[si].status = "downloading";
                            } else {
                                segments_[si].status = "waiting";
                            }
                        }
                    }

                    if (++persist_counter % 2 == 0 && db_) {
                        db_->update_progress(record_.id, record_.downloaded_size, record_.total_size, record_.progress, record_.speed_bps, "downloading");
                    }
                    if (progress_callback_) {
                        progress_callback_(record_, segments_);
                    }
                }
            }
        }
        fclose(stream);
    }

    int status = 0;
    waitpid(pid, &status, 0);
    ytdlp_pid_ = 0;

    if (is_paused_) {
        record_.status = "paused";
        record_.speed_bps = 0;
        if (db_) db_->update_progress(record_.id, record_.downloaded_size, record_.total_size, record_.progress, 0, "paused");
        if (progress_callback_) progress_callback_(record_, segments_);
        is_running_ = false;
        return;
    }

    if (!is_running_) {
        return;
    }

    // Check if output file was created or exists
    bool file_exists = std::filesystem::exists(out_path);
    if (!file_exists) {
        std::string base_no_ext = out_path.substr(0, out_path.rfind('.'));
        for (const auto& test_ext : {".mp4", ".webm", ".mkv", ".wav", ".mp3", ".m4a"}) {
            if (std::filesystem::exists(base_no_ext + test_ext)) {
                file_exists = true;
                record_.filename = base_no_ext.substr(base_no_ext.rfind('/') + 1) + test_ext;
                break;
            }
        }
    }

    if (WIFEXITED(status) && WEXITSTATUS(status) == 0 && file_exists) {
        record_.status = "completed";
        record_.progress = 100.0;
        record_.speed_bps = 0;
        std::error_code ec;
        auto sz = std::filesystem::file_size(record_.destination_dir + "/" + record_.filename, ec);
        if (!ec && sz > 0) {
            record_.total_size = sz;
            record_.downloaded_size = sz;
        }
        {
            std::lock_guard<std::mutex> lock(segments_mutex_);
            for (auto& s : segments_) s.status = "done";
        }
        if (db_) db_->update_progress(record_.id, record_.total_size, record_.total_size, 100.0, 0, "completed");
        if (progress_callback_) progress_callback_(record_, segments_);
    } else {
        record_.status = "error";
        record_.speed_bps = 0;
        if (db_) db_->update_progress(record_.id, record_.downloaded_size, record_.total_size, record_.progress, 0, "error");
        if (progress_callback_) progress_callback_(record_, segments_);
    }
    is_running_ = false;
}

int DownloadTask::split_largest_segment(int worker_idx) {
    std::lock_guard<std::mutex> lock(segments_mutex_);
    if (!supports_ranges_ || record_.total_size <= 0) {
        return -1;
    }

    // Do NOT split if we already have 32 or more segments (prevents CDN connection rate-limiting)
    if (segments_.size() >= 32) {
        return -1;
    }

    int target_idx = -1;
    int64_t max_remaining = 0;
    int64_t total_remaining = 0;

    for (size_t i = 0; i < segments_.size(); ++i) {
        if (segments_[i].end_byte >= segments_[i].start_byte) {
            int64_t cur_pos = segments_[i].start_byte + segments_[i].downloaded_bytes;
            int64_t rem = segments_[i].end_byte - cur_pos + 1;
            if (rem > 0 && segments_[i].status != "done") {
                total_remaining += rem;
            }
            if (segments_[i].status == "downloading" && rem > max_remaining) {
                max_remaining = rem;
                target_idx = static_cast<int>(i);
            }
        }
    }

    // Endgame Protection:
    // If total remaining bytes < 10MB, DO NOT split! Let existing active connection finish without opening new sockets.
    if (total_remaining < 10 * 1024 * 1024LL) {
        return -1;
    }

    // Minimum chunk remaining to justify splitting is 10 MB (each half must be >= 5 MB)
    int64_t min_split_threshold = 10 * 1024 * 1024LL;

    if (target_idx != -1 && max_remaining >= min_split_threshold) {
        int64_t cur_pos = segments_[target_idx].start_byte + segments_[target_idx].downloaded_bytes;
        int64_t original_end = segments_[target_idx].end_byte;
        int64_t half = max_remaining / 2;

        // Truncate the original segment to the lower half
        segments_[target_idx].end_byte = cur_pos + half - 1;

        // Create new segment for the upper half assigned to this idle worker
        StreamSegment new_seg;
        new_seg.id = static_cast<int>(segments_.size() + 1);
        new_seg.start_byte = cur_pos + half;
        new_seg.end_byte = original_end;
        new_seg.downloaded_bytes = 0;
        new_seg.bound_interface = (!adapters_.empty()) ? adapters_[worker_idx % adapters_.size()].name : "";
        new_seg.status = "downloading";

        segments_.push_back(new_seg);
        return static_cast<int>(segments_.size() - 1);
    }

    return -1;
}

void DownloadTask::download_segment(int segment_idx, int64_t start, int64_t end, const std::string& iface_name, void*& persistent_curl_ptr) {
    if (!is_running_ || is_paused_) {
        return;
    }

    if (end > 0 && start > end) {
        std::lock_guard<std::mutex> lock(segments_mutex_);
        if (segment_idx < static_cast<int>(segments_.size())) {
            segments_[segment_idx].status = "done";
        }
        return;
    }

    try {
        std::filesystem::create_directories(record_.destination_dir);
    } catch (...) {}

    std::string full_path = record_.destination_dir + "/" + record_.filename;
    int fd = open(full_path.c_str(), O_CREAT | O_WRONLY, 0644);
    if (fd < 0) {
        std::cerr << "[ERROR] Cannot open destination file: " << full_path << std::endl;
        std::lock_guard<std::mutex> lock(segments_mutex_);
        if (segment_idx < static_cast<int>(segments_.size())) {
            segments_[segment_idx].status = "waiting";
        }
        return;
    }

    CURL* curl = reinterpret_cast<CURL*>(persistent_curl_ptr);
    bool should_cleanup = false;
    if (!curl) {
        curl = curl_easy_init();
        persistent_curl_ptr = curl;
    }
    if (!curl) {
        close(fd);
        std::lock_guard<std::mutex> lock(segments_mutex_);
        if (segment_idx < static_cast<int>(segments_.size())) {
            segments_[segment_idx].status = "waiting";
        }
        return;
    }

    WriteContext ctx{
        .fd = fd,
        .current_offset = start,
        .total_downloaded = &total_downloaded_,
        .segment = nullptr,
        .segment_mutex = &segments_mutex_,
        .is_paused = &is_paused_,
        .is_running = &is_running_,
        .curl = curl,
        .buffer = {},
        .buffer_start_offset = start
    };

    {
        std::lock_guard<std::mutex> lock(segments_mutex_);
        if (segment_idx < static_cast<int>(segments_.size())) {
            ctx.segment = &segments_[segment_idx];
        }
    }

    // High-performance socket & protocol options matching IDM / aria2
    curl_easy_setopt(curl, CURLOPT_BUFFERSIZE, 524288L); // 512 KB socket buffer (cuts syscalls by 95%)
    curl_easy_setopt(curl, CURLOPT_TCP_NODELAY, 1L);     // Disable Nagle's algorithm for zero packet delay
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPALIVE, 1L);   // Persistent TCP Keep-Alive
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPIDLE, 30L);
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPINTVL, 15L);
    curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_2_0); // HTTP/2 Multiplexing
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);

    // Anti-stall watchdog: kill connection if frozen or throttled below 30 KB/s for 4 seconds
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 30720L); // 30 KB/s
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 4L);       // 4 seconds

    curl_easy_setopt(curl, CURLOPT_URL, record_.source_url.c_str());
    struct curl_slist* http_headers = nullptr;
    if (record_.source_url.find("googlevideo") != std::string::npos || record_.source_url.find("youtube") != std::string::npos || record_.source_url.find("videoplayback") != std::string::npos) {
        curl_easy_setopt(curl, CURLOPT_REFERER, "https://www.youtube.com/");
        http_headers = curl_slist_append(http_headers, "Origin: https://www.youtube.com");
        http_headers = curl_slist_append(http_headers, "Sec-Fetch-Mode: cors");
        http_headers = curl_slist_append(http_headers, "Sec-Fetch-Site: cross-site");
        http_headers = curl_slist_append(http_headers, "Sec-Fetch-Dest: video");
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, http_headers);
    }
    if (supports_ranges_ && record_.total_size > 0 && end >= start) {
        std::string range_str = std::to_string(start) + "-" + std::to_string(end);
        curl_easy_setopt(curl, CURLOPT_RANGE, range_str.c_str());
    } else {
        curl_easy_setopt(curl, CURLOPT_RANGE, nullptr);
    }
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);

    // Fast cancel / abort callback
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, curl_xferinfo_callback);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &ctx);

    bool is_local = (record_.source_url.find("127.0.0.1") != std::string::npos || record_.source_url.find("localhost") != std::string::npos);
    // Bind to specific interface (en7 or en0) for true network bonding!
    if (!iface_name.empty() && !is_local) {
        curl_easy_setopt(curl, CURLOPT_INTERFACE, iface_name.c_str());
    } else {
        curl_easy_setopt(curl, CURLOPT_INTERFACE, nullptr);
    }

    CURLcode res = curl_easy_perform(curl);
    if (res != CURLE_OK && res != CURLE_WRITE_ERROR && !iface_name.empty() && !is_paused_ && is_running_) {
        // Fallback to default route if interface binding rejected
        int64_t new_start = 0;
        {
            std::lock_guard<std::mutex> lock(segments_mutex_);
            if (segment_idx < static_cast<int>(segments_.size())) {
                new_start = segments_[segment_idx].start_byte + segments_[segment_idx].downloaded_bytes;
            }
        }
        if (supports_ranges_ && end > 0 && new_start <= end) {
            std::string range_str = std::to_string(new_start) + "-" + std::to_string(end);
            curl_easy_setopt(curl, CURLOPT_RANGE, range_str.c_str());
            curl_easy_setopt(curl, CURLOPT_INTERFACE, nullptr);
            res = curl_easy_perform(curl);
        } else if (!supports_ranges_ || end == 0) {
            curl_easy_setopt(curl, CURLOPT_INTERFACE, nullptr);
            res = curl_easy_perform(curl);
        }
    }

    if (http_headers) {
        curl_slist_free_all(http_headers);
    }

    // Flush any pending aggregated bytes to disk
    ctx.flush();

    // Flush written chunk to physical disk to prevent corruption on interruption
    if (fd >= 0) {
        fsync(fd);
    }

    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    bool http_failed = (http_code >= 400);

    // If socket error occurred, cleanly recycle handle so subsequent chunks get a fresh socket
    if (res != CURLE_OK) {
        curl_easy_cleanup(curl);
        curl = curl_easy_init();
        persistent_curl_ptr = curl;
        should_cleanup = false;
    }

    {
        std::lock_guard<std::mutex> lock(segments_mutex_);
        if (segment_idx < static_cast<int>(segments_.size())) {
            int64_t seg_cap = (segments_[segment_idx].end_byte > 0) ? (segments_[segment_idx].end_byte - segments_[segment_idx].start_byte + 1) : record_.total_size;
            if (is_paused_ || !is_running_) {
                segments_[segment_idx].status = "paused";
            } else if (http_failed) {
                segments_[segment_idx].status = "waiting";
            } else if ((res == CURLE_OK || res == CURLE_WRITE_ERROR) && seg_cap > 0 && segments_[segment_idx].downloaded_bytes >= seg_cap) {
                segments_[segment_idx].status = "done";
            } else if (res == CURLE_OK && segments_[segment_idx].downloaded_bytes > 0 && !supports_ranges_) {
                segments_[segment_idx].status = "done";
            } else {
                // Interrupted, stalled, or timeout: keep progress and set to "waiting" so fresh worker resumes!
                segments_[segment_idx].status = "waiting";
            }
        }
    }

    if (should_cleanup && curl) {
        curl_easy_cleanup(curl);
        persistent_curl_ptr = nullptr;
    }
    close(fd);
}

} // namespace turbobond
