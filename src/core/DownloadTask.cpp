#include "DownloadTask.hpp"
#include "Updater.hpp"
#include "Orchestrator.hpp"
#include <curl/curl.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <sys/stat.h>
#ifndef O_CREAT
#define O_CREAT _O_CREAT
#endif
#ifndef O_WRONLY
#define O_WRONLY _O_WRONLY
#endif
#ifndef O_APPEND
#define O_APPEND _O_APPEND
#endif
#ifndef O_BINARY
#define O_BINARY _O_BINARY
#endif
static inline int udm_open(const char* path, int flags, int mode) {
    return _open(path, flags | _O_BINARY, mode);
}
static inline int udm_close(int fd) { return _close(fd); }
static inline int64_t udm_write(int fd, const void* buf, size_t len) {
    return static_cast<int64_t>(_write(fd, buf, static_cast<unsigned int>(len)));
}
static inline int64_t udm_pwrite(int fd, const void* buf, size_t len, int64_t offset) {
    HANDLE h = reinterpret_cast<HANDLE>(_get_osfhandle(fd));
    if (h == INVALID_HANDLE_VALUE) return -1;
    OVERLAPPED ov{};
    uint64_t uoff = static_cast<uint64_t>(offset);
    ov.Offset = static_cast<DWORD>(uoff & 0xFFFFFFFFULL);
    ov.OffsetHigh = static_cast<DWORD>((uoff >> 32) & 0xFFFFFFFFULL);
    DWORD written = 0;
    if (!WriteFile(h, buf, static_cast<DWORD>(len), &written, &ov)) {
        return -1;
    }
    return static_cast<int64_t>(written);
}
static inline int udm_fsync(int fd) { return _commit(fd); }
static inline int udm_ftruncate(int fd, int64_t length) { return _chsize_s(fd, length) == 0 ? 0 : -1; }
static inline bool udm_is_executable(const char* p) { return p && _access(p, 0) == 0; }
static inline void udm_kill_pid(int64_t pid) {
    if (pid <= 0) return;
    HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pid));
    if (h) {
        TerminateProcess(h, 1);
        CloseHandle(h);
    }
}
#else
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <signal.h>
static inline int udm_open(const char* path, int flags, int mode) { return open(path, flags, mode); }
static inline int udm_close(int fd) { return close(fd); }
static inline int64_t udm_write(int fd, const void* buf, size_t len) { return static_cast<int64_t>(write(fd, buf, len)); }
static inline int64_t udm_pwrite(int fd, const void* buf, size_t len, int64_t offset) { return static_cast<int64_t>(pwrite(fd, buf, len, offset)); }
static inline int udm_fsync(int fd) { return fsync(fd); }
static inline int udm_ftruncate(int fd, int64_t length) { return ftruncate(fd, length); }
static inline bool udm_is_executable(const char* p) { return p && access(p, X_OK) == 0; }
static inline void udm_kill_pid(int64_t pid) {
    if (pid > 0) {
        kill(static_cast<pid_t>(pid), SIGTERM);
        kill(static_cast<pid_t>(pid), SIGKILL);
    }
}
#endif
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

    // In-memory write aggregation buffer (reduces pwrite system calls by 98%)
    std::vector<char> buffer;
    int64_t buffer_start_offset{0};
    int64_t uncommitted_segment_bytes{0};
    int64_t bytes_written_this_call{0};

    void flush() {
        if (!buffer.empty() && fd >= 0) {
            udm_pwrite(fd, buffer.data(), buffer.size(), buffer_start_offset);
            buffer.clear();
        }
        if (uncommitted_segment_bytes > 0 && segment && segment_mutex) {
            std::lock_guard<std::mutex> lock(*segment_mutex);
            segment->downloaded_bytes += uncommitted_segment_bytes;
            if (segment->end_byte > 0 && segment->downloaded_bytes >= (segment->end_byte - segment->start_byte + 1)) {
                segment->status = "done";
            }
            uncommitted_segment_bytes = 0;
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

    // Strict boundary protection without mutex lock overhead (using local current_offset)
    if (ctx->segment && ctx->segment->end_byte > 0 && ctx->segment->end_byte >= ctx->segment->start_byte) {
        int64_t seg_capacity = ctx->segment->end_byte - ctx->segment->start_byte + 1;
        int64_t already = ctx->current_offset - ctx->segment->start_byte;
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

    // Buffer in memory up to 1MB before calling pwrite (cuts syscall overhead by 98%)
    if (ctx->buffer.empty()) {
        ctx->buffer_start_offset = ctx->current_offset;
    }
    const char* data_ptr = reinterpret_cast<const char*>(contents);
    ctx->buffer.insert(ctx->buffer.end(), data_ptr, data_ptr + total_bytes);
    ctx->current_offset += total_bytes;

    if (ctx->total_downloaded) {
        ctx->total_downloaded->fetch_add(total_bytes);
    }
    ctx->uncommitted_segment_bytes += total_bytes;
    ctx->bytes_written_this_call += total_bytes;

    if (ctx->buffer.size() >= 1048576) {
        ctx->flush();
        ctx->buffer_start_offset = ctx->current_offset;
    }

    return total_bytes;
}

DownloadTask::DownloadTask(DownloadRecord record, std::shared_ptr<Database> db, std::vector<NetworkAdapter> adapters,
                           const std::string& cookies, const std::string& user_agent, const std::string& referer)
    : record_(std::move(record)), db_(std::move(db)), adapters_(std::move(adapters)),
      cookies_(cookies), user_agent_(user_agent), referer_(referer) {
    total_downloaded_ = record_.downloaded_size;
}

DownloadRecord DownloadTask::get_record() const {
    std::lock_guard<std::mutex> lock(record_mutex_);
    return record_;
}

int64_t DownloadTask::get_total_size() const {
    std::lock_guard<std::mutex> lock(record_mutex_);
    return record_.total_size;
}

void DownloadTask::async_probe() {
    if (is_running_ || is_probing_) return;
    is_probing_ = true;
    std::shared_ptr<DownloadTask> self = weak_from_this().lock();
    std::thread([this, self]() {
        probe_remote_file();
        is_probing_ = false;
    }).detach();
}

DownloadTask::~DownloadTask() {
    is_paused_ = true;
    is_running_ = false;
    int64_t p = ytdlp_pid_.load();
    if (p > 0) {
        udm_kill_pid(p);
    }
    {
        std::lock_guard<std::mutex> slock(stream_mutex_);
        if (stream_fd_ >= 0) {
            udm_close(stream_fd_);
            stream_fd_ = -1;
        }
    }
    if (monitor_thread_.joinable()) {
        if (std::this_thread::get_id() != monitor_thread_.get_id()) {
            monitor_thread_.join();
        } else {
            monitor_thread_.detach();
        }
    }
}

std::vector<StreamSegment> DownloadTask::get_segments() const {
    std::lock_guard<std::mutex> lock(segments_mutex_);
    return segments_;
}

void DownloadTask::start(ProgressCallback callback) {
    if (is_running_) return;

    // Ensure any previous monitor_thread_ (from a recent pause) finishes cleanly before starting a new run()
    is_paused_ = true;
    is_running_ = false;
    if (monitor_thread_.joinable()) {
        if (std::this_thread::get_id() != monitor_thread_.get_id()) {
            monitor_thread_.join();
        } else {
            monitor_thread_.detach();
        }
    }

    is_running_ = true;
    is_paused_ = false;
    progress_callback_ = callback;

    std::shared_ptr<DownloadTask> self = weak_from_this().lock();
    monitor_thread_ = std::thread([this, self]() {
        run();
    });
}

void DownloadTask::pause() {
    is_paused_ = true;
    is_running_ = false;
    int64_t p = ytdlp_pid_.load();
    if (p > 0) {
        udm_kill_pid(p);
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
    int64_t p = ytdlp_pid_.load();
    if (p > 0) {
        udm_kill_pid(p);
    }
    {
        std::lock_guard<std::mutex> slock(stream_mutex_);
        if (stream_fd_ >= 0) {
            udm_close(stream_fd_);
            stream_fd_ = -1;
        }
    }
    if (monitor_thread_.joinable()) {
        if (std::this_thread::get_id() != monitor_thread_.get_id()) {
            std::shared_ptr<DownloadTask> self = weak_from_this().lock();
            std::thread([self, th = std::move(monitor_thread_)]() mutable {
                if (th.joinable()) {
                    th.join();
                }
            }).detach();
        }
    }
}

void DownloadTask::update_destination(const std::string& filename, const std::string& dir) {
    std::lock_guard<std::mutex> lock(record_mutex_);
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
    std::string content_disposition_filename;
    std::string content_type;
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

    if (lower.find("content-disposition:") != std::string::npos) {
        std::string h = header;
        // Parse RFC 5987 / RFC 6266 filename*=UTF-8''...
        size_t star_pos = h.find("filename*=");
        if (star_pos != std::string::npos) {
            size_t val_start = star_pos + 10;
            size_t quote1 = h.find("''", val_start);
            if (quote1 != std::string::npos) val_start = quote1 + 2;
            size_t end = h.find_first_of(";\r\n", val_start);
            std::string raw_fn = h.substr(val_start, (end == std::string::npos) ? std::string::npos : (end - val_start));
            while (!raw_fn.empty() && (raw_fn.front() == ' ' || raw_fn.front() == '"')) raw_fn.erase(raw_fn.begin());
            while (!raw_fn.empty() && (raw_fn.back() == ' ' || raw_fn.back() == '"' || raw_fn.back() == '\r' || raw_fn.back() == '\n')) raw_fn.pop_back();
            data->content_disposition_filename = raw_fn;
        } else {
            size_t fn_pos = h.find("filename=");
            if (fn_pos != std::string::npos) {
                size_t val_start = fn_pos + 9;
                while (val_start < h.size() && (h[val_start] == ' ' || h[val_start] == '"')) val_start++;
                size_t val_end = val_start;
                while (val_end < h.size() && h[val_end] != '"' && h[val_end] != ';' && h[val_end] != '\r' && h[val_end] != '\n') val_end++;
                std::string raw_fn = h.substr(val_start, val_end - val_start);
                while (!raw_fn.empty() && (raw_fn.front() == ' ' || raw_fn.front() == '"')) raw_fn.erase(raw_fn.begin());
                while (!raw_fn.empty() && (raw_fn.back() == ' ' || raw_fn.back() == '"' || raw_fn.back() == '\r' || raw_fn.back() == '\n')) raw_fn.pop_back();
                data->content_disposition_filename = raw_fn;
            }
        }
    }

    if (lower.find("content-type:") != std::string::npos) {
        size_t colon = lower.find(':');
        if (colon != std::string::npos) {
            std::string ct = lower.substr(colon + 1);
            while (!ct.empty() && std::isspace(static_cast<unsigned char>(ct.front()))) ct.erase(ct.begin());
            size_t semi = ct.find(';');
            if (semi != std::string::npos) ct = ct.substr(0, semi);
            while (!ct.empty() && std::isspace(static_cast<unsigned char>(ct.back()))) ct.pop_back();
            data->content_type = ct;
        }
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

static std::string extract_chrome_major_version(const std::string& ua) {
    size_t pos = ua.find("Chrome/");
    if (pos != std::string::npos) {
        size_t start = pos + 7;
        size_t dot = ua.find('.', start);
        if (dot != std::string::npos && (dot - start) <= 4) {
            return ua.substr(start, dot - start);
        }
    }
    return "131";
}

bool DownloadTask::probe_remote_file() {
    if ((!is_running_ && !is_probing_) || is_paused_) {
        return false;
    }

    turbobond::AppSettings settings;
    if (db_) settings = db_->get_settings();

    // If it's a recognized streaming URL and extraction is not set to direct stream, yt-dlp will handle probe
    if (is_streaming_url(record_.source_url, settings) && settings.streaming_method != "direct") {
        return (get_total_size() > 0);
    }

    bool has_dummy_filename = (record_.filename.rfind("download_", 0) == 0 || record_.filename.ends_with(".bin") || record_.filename.rfind("Document_", 0) == 0);
    // If total_size was already provided and filename is known, trust it (unless active probe requested)!
    if (get_total_size() > 0 && !has_dummy_filename && !is_probing_) {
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
                {
                    std::lock_guard<std::mutex> lock(record_mutex_);
                    record_.total_size = clen_val;
                }
                supports_ranges_ = true;
                return true;
            }
        } catch (...) {}
    }

    if (is_streaming_url(record_.source_url, settings)) {
        return (get_total_size() > 0);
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
#ifdef _WIN32
    curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, CURLSSLOPT_NATIVE_CA);
#endif
    curl_easy_setopt(curl, CURLOPT_USERAGENT, user_agent_.empty() ? BROWSER_USER_AGENT : user_agent_.c_str());
    if (!cookies_.empty()) {
        curl_easy_setopt(curl, CURLOPT_COOKIE, cookies_.c_str());
    }
    if (!referer_.empty()) {
        curl_easy_setopt(curl, CURLOPT_REFERER, referer_.c_str());
    }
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
    } else {
        std::string chrome_ver = extract_chrome_major_version(user_agent_.empty() ? BROWSER_USER_AGENT : user_agent_);
        std::string sec_ch_ua = "\"Google Chrome\";v=\"" + chrome_ver + "\", \"Chromium\";v=\"" + chrome_ver + "\", \"Not_A Brand\";v=\"24\"";
        headers = curl_slist_append(headers, ("Sec-CH-UA: " + sec_ch_ua).c_str());
        headers = curl_slist_append(headers, "Sec-CH-UA-Mobile: ?0");
#ifdef _WIN32
        headers = curl_slist_append(headers, "Sec-CH-UA-Platform: \"Windows\"");
#else
        headers = curl_slist_append(headers, "Sec-CH-UA-Platform: \"macOS\"");
#endif
        headers = curl_slist_append(headers, "Upgrade-Insecure-Requests: 1");
        headers = curl_slist_append(headers, "Accept: text/html,application/xhtml+xml,application/xml;q=0.9,image/avif,image/webp,image/apng,*/*;q=0.8,application/signed-exchange;v=b3;q=0.7");
        headers = curl_slist_append(headers, "Accept-Language: en-US,en;q=0.9");
        headers = curl_slist_append(headers, "Sec-Fetch-Site: cross-site");
        headers = curl_slist_append(headers, "Sec-Fetch-Mode: navigate");
        headers = curl_slist_append(headers, "Sec-Fetch-Dest: document");
        headers = curl_slist_append(headers, "Sec-Fetch-User: ?1");
    }
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_SSL_CIPHER_LIST, "TLS_AES_128_GCM_SHA256:TLS_AES_256_GCM_SHA384:TLS_CHACHA20_POLY1305_SHA256:ECDHE-ECDSA-AES128-GCM-SHA256:ECDHE-RSA-AES128-GCM-SHA256:ECDHE-ECDSA-AES256-GCM-SHA384:ECDHE-RSA-AES256-GCM-SHA384:ECDHE-ECDSA-CHACHA20-POLY1305:ECDHE-RSA-CHACHA20-POLY1305");

    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_UNRESTRICTED_AUTH, 1L);
    curl_easy_setopt(curl, CURLOPT_COOKIEFILE, "");
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 8L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 12L);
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
    char* effective_url = nullptr;
    curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &effective_url);
    bool redirected_to_login = false;
    if (effective_url) {
        std::string eff_str = effective_url;
        if ((eff_str.find("accounts.google.com") != std::string::npos || eff_str.find("/login") != std::string::npos || eff_str.find("/signin") != std::string::npos) &&
            record_.source_url.find("accounts.google.com") == std::string::npos && record_.source_url.find("/login") == std::string::npos) {
            redirected_to_login = true;
        }
    }
    if (redirected_to_login) {
        response_code = 401;
    }
    last_http_code_ = static_cast<int>(response_code);

    if (headers) {
        curl_slist_free_all(headers);
        headers = nullptr;
    }

    if ((!is_running_ && !is_probing_) || is_paused_) {
        curl_easy_cleanup(curl);
        return false;
    }

    bool probe_ok = false;
    if (!redirected_to_login && res == CURLE_OK && (response_code == 200 || response_code == 206)) {
        probe_ok = true;
    } else if (!redirected_to_login && !is_streaming_server && (is_running_ || is_probing_) && !is_paused_) {
        // Fallback: test with Range: bytes=0-0 GET request if HEAD failed, returned 403 or 405
        struct curl_slist* get_headers = nullptr;
        get_headers = curl_slist_append(get_headers, "Sec-CH-UA: \"Chromium\";v=\"130\", \"Google Chrome\";v=\"130\", \"Not?A_Brand\";v=\"99\"");
        get_headers = curl_slist_append(get_headers, "Sec-CH-UA-Mobile: ?0");
#ifdef _WIN32
        get_headers = curl_slist_append(get_headers, "Sec-CH-UA-Platform: \"Windows\"");
#else
        get_headers = curl_slist_append(get_headers, "Sec-CH-UA-Platform: \"macOS\"");
#endif
        get_headers = curl_slist_append(get_headers, "Upgrade-Insecure-Requests: 1");
        get_headers = curl_slist_append(get_headers, "Accept: text/html,application/xhtml+xml,application/xml;q=0.9,image/avif,image/webp,image/apng,*/*;q=0.8");
        get_headers = curl_slist_append(get_headers, "Accept-Language: en-US,en;q=0.9");
        get_headers = curl_slist_append(get_headers, "Sec-Fetch-Site: same-site");
        get_headers = curl_slist_append(get_headers, "Sec-Fetch-Mode: navigate");
        get_headers = curl_slist_append(get_headers, "Sec-Fetch-Dest: document");
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, get_headers);

        curl_easy_setopt(curl, CURLOPT_NOBODY, 0L);
        curl_easy_setopt(curl, CURLOPT_RANGE, "0-0");
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +[](void*, size_t s, size_t n, void*) -> size_t { return s * n; });
        res = curl_easy_perform(curl);
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response_code);
        char* get_eff_url = nullptr;
        curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &get_eff_url);
        if (get_eff_url) {
            std::string eff_str = get_eff_url;
            if ((eff_str.find("accounts.google.com") != std::string::npos || eff_str.find("/login") != std::string::npos || eff_str.find("/signin") != std::string::npos) &&
                record_.source_url.find("accounts.google.com") == std::string::npos && record_.source_url.find("/login") == std::string::npos) {
                redirected_to_login = true;
                response_code = 401;
            }
        }
        last_http_code_ = static_cast<int>(response_code);
        if (get_headers) curl_slist_free_all(get_headers);

        if (!redirected_to_login && res == CURLE_OK && (response_code == 206 || response_code == 200)) {
            probe_ok = true;
        }
    }

    // Content-Type validation: If target is a binary file (.wav, .zip, .mp4, etc.)
    // but the server returned HTML (text/html) and no Content-Disposition, it is a web landing page!
    if (probe_ok && !probe.content_type.empty() && probe.content_type.find("text/html") != std::string::npos && probe.content_disposition_filename.empty()) {
        std::string ext = "";
        size_t dot = record_.filename.rfind('.');
        if (dot != std::string::npos) ext = record_.filename.substr(dot + 1);
        for (auto& c : ext) c = std::tolower(c);
        static const std::unordered_set<std::string> binary_exts = {
            "wav", "mp3", "flac", "aac", "ogg", "zip", "rar", "7z", "tar", "gz", "dmg", "iso", "pkg", "exe", "bin", "apk", "mp4", "mkv", "avi", "mov"
        };
        if (binary_exts.count(ext) > 0) {
            probe_ok = false;
            std::lock_guard<std::mutex> lock(record_mutex_);
            record_.error_message = "Server returned HTML webpage instead of binary file. Download natively in browser.";
            last_http_code_ = 406;
        }
    }

    if (!probe_ok) {
        probe.total_size = 0;
        {
            std::lock_guard<std::mutex> lock(record_mutex_);
            record_.total_size = 0;
            if (redirected_to_login || response_code == 403 || response_code == 401) {
                record_.error_message = redirected_to_login ? "Authentication required (Redirected to login)" : ("HTTP " + std::to_string(response_code) + " Forbidden (Authentication required)");
            }
        }
        supports_ranges_ = false;
    } else {
        {
            std::lock_guard<std::mutex> lock(record_mutex_);
            if (probe.total_size > 0) {
                record_.total_size = probe.total_size;
            } else {
                curl_off_t cl = 0;
                curl_easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &cl);
                if (cl > 0) {
                    record_.total_size = cl;
                }
            }
        }
        supports_ranges_ = (response_code == 206) || probe.supports_ranges;
    }

    // Check if server provided real filename via Content-Disposition header
    if (!probe.content_disposition_filename.empty()) {
        std::string decoded_fn = Orchestrator::url_decode(probe.content_disposition_filename);
        bool has_dummy = (record_.filename.rfind("download_", 0) == 0 || record_.filename.ends_with(".bin") || record_.filename.rfind("Document_", 0) == 0);
        if (!decoded_fn.empty() && (has_dummy || record_.filename.find('.') == std::string::npos)) {
            std::string new_dir = record_.destination_dir;
            if (db_) {
                AppSettings s = db_->get_settings();
                std::string cat_str = Orchestrator::category_to_string(Orchestrator::get_category(decoded_fn));
                new_dir = s.default_download_dir + "/" + cat_str;
            }
            update_destination(decoded_fn, new_dir);
            if (db_) {
                std::lock_guard<std::mutex> lock(record_mutex_);
                db_->save_download(record_);
            }
            std::cout << "[UDM] Discovered real filename from Content-Disposition: " << decoded_fn << " (" << get_total_size() << " bytes)" << std::endl;
        }
    } else if (db_ && get_total_size() > 0) {
        std::lock_guard<std::mutex> lock(record_mutex_);
        db_->save_download(record_);
    }

    curl_easy_cleanup(curl);
    probed_ = true;
    return (get_total_size() > 0);
}

bool DownloadTask::write_stream_chunk(const char* data, size_t size, int64_t offset, bool is_eof, int64_t total_size) {
    std::lock_guard<std::mutex> lock(stream_mutex_);

    if (stream_fd_ < 0 && (!is_eof || (data && size > 0))) {
        try {
            std::filesystem::create_directories(record_.destination_dir);
        } catch (...) {}
        std::string full_dest_path = record_.destination_dir + "/" + record_.filename;
        stream_fd_ = udm_open(full_dest_path.c_str(), O_CREAT | O_WRONLY | (offset >= 0 ? 0 : O_APPEND), 0644);
        if (stream_fd_ < 0) {
            std::cerr << "[UDM Stream] Error opening destination file: " << full_dest_path << std::endl;
            return false;
        }
    }

    if (total_size > 0 && record_.total_size <= 0) {
        std::lock_guard<std::mutex> rlock(record_mutex_);
        record_.total_size = total_size;
    }

    if (data && size > 0 && stream_fd_ >= 0) {
        int64_t written = 0;
        if (offset >= 0) {
            written = udm_pwrite(stream_fd_, data, size, offset);
        } else {
            written = udm_write(stream_fd_, data, size);
        }
        if (written > 0) {
            total_downloaded_.fetch_add(written);

            auto now = std::chrono::steady_clock::now();
            auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_stream_speed_calc_).count();
            if (elapsed_ms >= 400) {
                int64_t cur_bytes = total_downloaded_.load();
                int64_t diff = cur_bytes - last_stream_bytes_;
                if (elapsed_ms > 0) {
                    record_.speed_bps = (diff * 1000) / elapsed_ms;
                }
                last_stream_speed_calc_ = now;
                last_stream_bytes_ = cur_bytes;

                if (record_.total_size > 0) {
                    record_.progress = std::min(100.0, (static_cast<double>(cur_bytes) / record_.total_size) * 100.0);
                    if (record_.speed_bps > 0) {
                        int64_t remaining_bytes = record_.total_size - cur_bytes;
                        int64_t eta_secs = remaining_bytes / record_.speed_bps;
                        int h = static_cast<int>(eta_secs / 3600);
                        int m = static_cast<int>((eta_secs % 3600) / 60);
                        int s = static_cast<int>(eta_secs % 60);
                        char buf[32];
                        snprintf(buf, sizeof(buf), "%02d:%02d:%02d", h, m, s);
                        record_.eta = buf;
                    }
                } else {
                    record_.progress = 0.0;
                    record_.eta = "--:--:--";
                }
                record_.downloaded_size = cur_bytes;
                if (db_) {
                    db_->update_progress(record_.id, cur_bytes, record_.total_size, record_.progress, record_.speed_bps, "downloading");
                }
                if (progress_callback_) {
                    progress_callback_(record_, segments_);
                }
            }
        }
    }

    // Auto-complete if explicit EOF received OR if all expected bytes have arrived
    bool reached_end = is_eof;
    if (!reached_end && record_.total_size > 0 && total_downloaded_.load() >= record_.total_size) {
        reached_end = true;
    }

    if (reached_end) {
        if (stream_fd_ >= 0) {
            udm_fsync(stream_fd_);
            udm_close(stream_fd_);
            stream_fd_ = -1;
        }
        int64_t final_bytes = total_downloaded_.load();
        {
            std::lock_guard<std::mutex> rlock(record_mutex_);
            record_.status = "completed";
            record_.downloaded_size = final_bytes;
            if (record_.total_size <= 0) record_.total_size = final_bytes;
            record_.progress = 100.0;
            record_.speed_bps = 0;
            record_.eta = "00:00:00";
        }
        if (db_) {
            db_->update_progress(record_.id, final_bytes, record_.total_size, 100.0, 0, "completed");
        }
        if (progress_callback_) {
            progress_callback_(record_, segments_);
        }
        is_running_ = false;
        std::cout << "[UDM Stream] Stream tunnel completed: " << record_.filename << " (" << final_bytes << " bytes)" << std::endl;
    }
    return true;
}

void DownloadTask::run() {
    try {
        if (is_stream_tunnel_) {
            {
                std::lock_guard<std::mutex> lock(record_mutex_);
                record_.status = "downloading";
            }
            is_running_ = true;
            last_stream_speed_calc_ = std::chrono::steady_clock::now();
            last_stream_bytes_ = total_downloaded_.load();
            if (db_) db_->update_progress(record_.id, record_.downloaded_size, record_.total_size, record_.progress, 0, "downloading");
            if (progress_callback_) progress_callback_(record_, segments_);

            while (is_running_ && !is_paused_) {
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
            }
            std::lock_guard<std::mutex> slock(stream_mutex_);
            if (stream_fd_ >= 0) {
                udm_close(stream_fd_);
                stream_fd_ = -1;
            }
            return;
        }

        record_.status = "downloading";
        record_.error_message.clear();
        fatal_auth_errors_ = 0;
        consecutive_auth_errors_ = 0;
        last_http_code_ = 0;
        turbobond::AppSettings settings;
        if (db_) settings = db_->get_settings();

        bool is_stream = is_streaming_url(record_.source_url, settings);
        if (is_stream && settings.streaming_method != "direct") {
            run_ytdlp();
            return;
        }

        if (record_.total_size <= 0 || !probed_) {
            int64_t known_total = record_.total_size;
            probe_remote_file();
            if (record_.total_size <= 0 && known_total > 0) {
                std::lock_guard<std::mutex> lock(record_mutex_);
                record_.total_size = known_total;
            }
            if (!is_running_ || is_paused_) {
                return;
            }
            if ((last_http_code_ == 403 || last_http_code_ == 401 || !record_.error_message.empty()) && record_.total_size <= 0) {
                {
                    std::lock_guard<std::mutex> lock(record_mutex_);
                    record_.status = "error";
                    if (record_.error_message.empty()) {
                        record_.error_message = "HTTP " + std::to_string(last_http_code_.load()) + " Forbidden (Cloudflare verification or login required)";
                    }
                    record_.speed_bps = 0;
                }
                if (db_) {
                    db_->update_progress(record_.id, 0, record_.total_size, record_.progress, 0, "error");
                }
                if (progress_callback_) {
                    progress_callback_(record_, get_segments());
                }
                is_running_ = false;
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

        // Adaptive piece size: 100MB for 1GB+ movies, 64MB for medium files, 16MB for smaller files
        int64_t piece_size = 64 * 1024 * 1024LL;
        if (record_.total_size >= 1024LL * 1024 * 1024LL) {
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

        // Determine parallel worker count from settings (Auto = 16 for >=16MB, 24 for >=128MB)
        int max_parallel = (record_.total_size >= 128 * 1024 * 1024LL) ? 24 : 16;
        if (db_) {
            auto s = db_->get_settings();
            if (s.max_connections > 0) max_parallel = s.max_connections;
        }
        if (!supports_ranges_ || record_.total_size <= 0) {
            max_parallel = 1;
        }

        // Ensure enough pieces exist to saturate all parallel workers
        if (record_.total_size >= 5 * 1024 * 1024LL && max_parallel > 1) {
            int64_t target_piece = record_.total_size / max_parallel;
            if (target_piece < 2 * 1024 * 1024LL) target_piece = 2 * 1024 * 1024LL;
            if (target_piece < piece_size) piece_size = target_piece;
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

        // Open persistent destination file once for all workers (avoids per-chunk open/close syscall overhead)
        try {
            std::filesystem::create_directories(record_.destination_dir);
        } catch (...) {}
        std::string full_dest_path = record_.destination_dir + "/" + record_.filename;
        int shared_fd = udm_open(full_dest_path.c_str(), O_CREAT | O_RDWR, 0644);
        if (shared_fd >= 0) {
            if (record_.total_size > 0) {
                udm_ftruncate(shared_fd, record_.total_size);
            }
        }

        size_t total_segs = 0;
        {
            std::lock_guard<std::mutex> lock(segments_mutex_);
            total_segs = segments_.size();
        }
        int active_workers = std::min<int>(max_parallel, static_cast<int>(total_segs));
        if (active_workers < 1) active_workers = 1;

        // Prefer wired Ethernet adapters when available so slower Wi-Fi does not bottleneck 100+ MB/s downloads
        std::vector<NetworkAdapter> preferred_adapters;
        for (const auto& ad : adapters_) {
            if (ad.type == "ethernet") preferred_adapters.push_back(ad);
        }
        const auto& active_pool = preferred_adapters.empty() ? adapters_ : preferred_adapters;

        // Launch dynamic worker pool with dedicated per-worker network interface pinning
        worker_threads_.clear();
        for (int w = 0; w < active_workers; ++w) {
            worker_threads_.emplace_back([this, w, shared_fd, &queue_mutex, &piece_queue, active_pool]() {
                CURL* persistent_curl = curl_easy_init();
                if (!persistent_curl) return;
                void* persistent_curl_ptr = persistent_curl;

                // Dedicated interface for this worker to prevent connection teardowns across NICs
                std::string worker_iface = (!active_pool.empty()) ? active_pool[w % active_pool.size()].name : "";

                while (is_running_ && !is_paused_) {
                    if (consecutive_auth_errors_.load() >= 8) {
                        break;
                    }
                    int piece_idx = -1;
                    {
                        std::lock_guard<std::mutex> lock(queue_mutex);
                        if (!piece_queue.empty()) {
                            piece_idx = piece_queue.front();
                            piece_queue.pop();
                        }
                    }

                    // Direct waiting check: ensure no waiting piece is ever orphaned
                    if (piece_idx == -1) {
                        std::lock_guard<std::mutex> lock(segments_mutex_);
                        for (size_t i = 0; i < segments_.size(); ++i) {
                            if (segments_[i].status == "waiting") {
                                int64_t seg_cap = (segments_[i].end_byte > 0) ? (segments_[i].end_byte - segments_[i].start_byte + 1) : record_.total_size;
                                if (seg_cap <= 0 || segments_[i].downloaded_bytes < seg_cap) {
                                    piece_idx = static_cast<int>(i);
                                    segments_[i].status = "downloading";
                                    break;
                                } else {
                                    segments_[i].status = "done";
                                }
                            }
                        }
                    }

                    if (piece_idx == -1) {
                        // Check if all segments are completed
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
                            std::lock_guard<std::mutex> qlock(queue_mutex);
                            piece_queue.push(first_waiting_idx);
                        } else {
                            std::this_thread::sleep_for(std::chrono::milliseconds(50));
                        }
                        continue;
                    }

                    StreamSegment seg;
                    {
                        std::lock_guard<std::mutex> lock(segments_mutex_);
                        seg = segments_[piece_idx];
                        segments_[piece_idx].status = "downloading";
                        segments_[piece_idx].bound_interface = worker_iface;
                        seg.bound_interface = worker_iface;
                    }

                    int64_t seg_start = supports_ranges_ ? (seg.start_byte + seg.downloaded_bytes) : 0;
                    int64_t seg_end = seg.end_byte;

                    download_segment(piece_idx, seg_start, seg_end, worker_iface, persistent_curl_ptr, shared_fd);
                    persistent_curl = reinterpret_cast<CURL*>(persistent_curl_ptr);

                    // If server rejected Range requests mid-download, collapse to a single full-file stream on piece 0
                    if (!supports_ranges_ && seg.start_byte > 0) {
                        std::lock_guard<std::mutex> lock(segments_mutex_);
                        if (!segments_.empty()) {
                            segments_.resize(1);
                            segments_[0].id = 1;
                            segments_[0].start_byte = 0;
                            segments_[0].end_byte = (record_.total_size > 0) ? (record_.total_size - 1) : 0;
                            segments_[0].downloaded_bytes = 0;
                            segments_[0].status = "waiting";
                            total_downloaded_ = 0;
                            std::lock_guard<std::mutex> qlock(queue_mutex);
                            std::queue<int> empty_q;
                            piece_queue.swap(empty_q);
                            piece_queue.push(0);
                        }
                        continue;
                    }

                    bool piece_done = false;
                    bool piece_retry = false;
                    {
                        std::lock_guard<std::mutex> lock(segments_mutex_);
                        if (piece_idx < static_cast<int>(segments_.size())) {
                            if (segments_[piece_idx].status == "done") {
                                piece_done = true;
                            } else if (segments_[piece_idx].status == "waiting") {
                                piece_retry = true;
                            }
                        }
                    }

                    if (piece_done) {
                        // Signal monitoring thread to persist segments in a single batched transaction
                        segments_dirty_.store(true);
                    } else if (piece_retry && is_running_ && !is_paused_ && consecutive_auth_errors_.load() < 8) {
                        // Back off outside queue_mutex so other workers aren't blocked;
                        // rate-limited servers (429/503/403) get a longer pause so active slots can finish
                        int last_code = last_http_code_.load();
                        int backoff_ms = (last_code == 429 || last_code == 503 || last_code == 403) ? 800 : 150;
                        std::this_thread::sleep_for(std::chrono::milliseconds(backoff_ms));
                        std::lock_guard<std::mutex> lock(queue_mutex);
                        piece_queue.push(piece_idx);
                    }
                }

                if (persistent_curl) {
                    curl_easy_cleanup(persistent_curl);
                }
            });
        }

        // Monitoring loop (calculates verified speed, updates DB, and notifies GUI)
        struct SpeedSample {
            std::chrono::steady_clock::time_point time;
            int64_t bytes;
        };
        std::deque<SpeedSample> speed_samples;
        speed_samples.push_back({std::chrono::steady_clock::now(), total_downloaded_.load()});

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

            // High-precision rolling window speed calculation (2.0-second window across 4 samples)
            auto now = std::chrono::steady_clock::now();
            speed_samples.push_back({now, current});
            while (speed_samples.size() > 5) {
                speed_samples.pop_front();
            }

            double window_speed = 0.0;
            if (speed_samples.size() >= 2) {
                auto dt_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                    speed_samples.back().time - speed_samples.front().time).count();
                int64_t db_bytes = speed_samples.back().bytes - speed_samples.front().bytes;
                if (dt_ms > 0 && db_bytes >= 0) {
                    window_speed = (static_cast<double>(db_bytes) * 1000.0) / static_cast<double>(dt_ms);
                }
            }

            // Smooth rolling speed with EMA (alpha = 0.35)
            if (smoothed_speed <= 0.0 && window_speed > 0.0) {
                smoothed_speed = window_speed;
            } else if (window_speed > 0.0) {
                double alpha = 0.35;
                smoothed_speed = (alpha * window_speed) + ((1.0 - alpha) * smoothed_speed);
            } else if (!any_downloading && segments_all_done) {
                smoothed_speed = 0.0;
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

            // Asynchronously persist segment progress to SQLite in a single transaction if dirty
            if (segments_dirty_.exchange(false) && db_) {
                db_->save_segments(record_.id, get_segments());
            } else if (++persist_counter % 4 == 0 && db_) {
                db_->save_segments(record_.id, get_segments());
            }

            if (db_) {
                db_->update_progress(record_.id, current, record_.total_size, record_.progress, record_.speed_bps, record_.status);
            }

            if (progress_callback_) {
                progress_callback_(record_, get_segments());
            }

            // Fatal auth failure detection (HTTP 403 / 401 Forbidden or expired link)
            if (consecutive_auth_errors_.load() >= 8 ||
                ((fatal_auth_errors_.load() >= 2 || last_http_code_ == 403 || last_http_code_ == 401) && current == 0 && !any_downloading)) {
                {
                    std::lock_guard<std::mutex> lock(record_mutex_);
                    record_.status = "error";
                    record_.error_message = (current > 0)
                        ? "Download stopped: link expired or server rejected remaining segments (HTTP 403/401)"
                        : "HTTP 403 Forbidden: Cloudflare verification or authentication required";
                    record_.speed_bps = 0;
                }
                if (db_) {
                    db_->update_progress(record_.id, current, record_.total_size, record_.progress, 0, "error");
                }
                if (progress_callback_) {
                    progress_callback_(record_, get_segments());
                }
                is_running_ = false;
                break;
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

        // Flush and close shared destination file descriptor
        if (shared_fd >= 0) {
            if (record_.status == "completed") {
                udm_fsync(shared_fd);
            }
            udm_close(shared_fd);
            shared_fd = -1;
        }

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

#ifdef _WIN32
    std::string managed_ytdlp = Updater::get_managed_bin_dir() + "\\yt-dlp.exe";
#else
    std::string managed_ytdlp = Updater::get_managed_bin_dir() + "/yt-dlp";
#endif
    std::string ytdlp_path = "";
    if (udm_is_executable(managed_ytdlp.c_str())) {
        ytdlp_path = managed_ytdlp;
    } else if (!settings.ytdlp_path.empty() && udm_is_executable(settings.ytdlp_path.c_str())) {
        ytdlp_path = settings.ytdlp_path;
    }
    if (ytdlp_path.empty()) {
#ifdef _WIN32
        const char* candidates[] = { "yt-dlp.exe", "yt-dlp" };
#else
        const char* candidates[] = {
            "/opt/homebrew/bin/yt-dlp",
            "/usr/local/bin/yt-dlp",
            "/usr/bin/yt-dlp",
            "yt-dlp"
        };
#endif
        for (const char* c : candidates) {
            if (udm_is_executable(c)) {
                ytdlp_path = c;
                break;
            }
        }
    }
    if (ytdlp_path.empty()) {
#ifdef _WIN32
        ytdlp_path = "yt-dlp.exe";
#else
        ytdlp_path = "/opt/homebrew/bin/yt-dlp";
#endif
    }

#ifdef _WIN32
    std::string managed_ffmpeg = Updater::get_managed_bin_dir() + "\\ffmpeg.exe";
#else
    std::string managed_ffmpeg = Updater::get_managed_bin_dir() + "/ffmpeg";
#endif
    std::string ffmpeg_path = "";
    if (udm_is_executable(managed_ffmpeg.c_str())) {
        ffmpeg_path = managed_ffmpeg;
    } else if (!settings.ffmpeg_path.empty() && udm_is_executable(settings.ffmpeg_path.c_str())) {
        ffmpeg_path = settings.ffmpeg_path;
    }
    if (ffmpeg_path.empty()) {
#ifdef _WIN32
        const char* ffmpeg_candidates[] = { "ffmpeg.exe", "ffmpeg" };
#else
        const char* ffmpeg_candidates[] = {
            "/opt/homebrew/bin/ffmpeg",
            "/usr/local/bin/ffmpeg",
            "/usr/bin/ffmpeg",
            "ffmpeg"
        };
#endif
        for (const char* c : ffmpeg_candidates) {
            if (udm_is_executable(c)) {
                ffmpeg_path = c;
                break;
            }
        }
    }

    if (!udm_is_executable(ytdlp_path.c_str()) && ytdlp_path != "yt-dlp" && ytdlp_path != "yt-dlp.exe") {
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
        if (fn_lower.find("4320p") != std::string::npos || fn_lower.find("8k") != std::string::npos) max_h = 4320;
        else if (fn_lower.find("2160p") != std::string::npos || fn_lower.find("4k") != std::string::npos) max_h = 2160;
        else if (fn_lower.find("1440p") != std::string::npos || fn_lower.find("2k") != std::string::npos) max_h = 1440;
        else if (fn_lower.find("1080p") != std::string::npos) max_h = 1080;
        else if (fn_lower.find("720p") != std::string::npos) max_h = 720;
        else if (fn_lower.find("480p") != std::string::npos) max_h = 480;
        else if (fn_lower.find("360p") != std::string::npos) max_h = 360;

        if (max_h == 0) {
            if (settings.streaming_quality == "4320p") max_h = 4320;
            else if (settings.streaming_quality == "2160p") max_h = 2160;
            else if (settings.streaming_quality == "1440p") max_h = 1440;
            else if (settings.streaming_quality == "1080p") max_h = 1080;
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

#ifdef _WIN32
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE hReadPipe = nullptr, hWritePipe = nullptr;
    if (!CreatePipe(&hReadPipe, &hWritePipe, &sa, 0)) {
        record_.status = "error";
        if (db_) db_->update_progress(record_.id, 0, record_.total_size, 0, 0, "error");
        is_running_ = false;
        return;
    }
    SetHandleInformation(hReadPipe, HANDLE_FLAG_INHERIT, 0);

    std::string cmdline;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i > 0) cmdline += " ";
        cmdline += "\"" + args[i] + "\"";
    }
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = hWritePipe;
    si.hStdError = hWritePipe;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessA(nullptr, cmdline.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(hReadPipe);
        CloseHandle(hWritePipe);
        record_.status = "error";
        if (db_) db_->update_progress(record_.id, 0, record_.total_size, 0, 0, "error");
        is_running_ = false;
        return;
    }
    CloseHandle(hWritePipe);
    ytdlp_pid_ = static_cast<int64_t>(pi.dwProcessId);
    record_.status = "downloading";
    int pipe_read_fd = _open_osfhandle(reinterpret_cast<intptr_t>(hReadPipe), _O_RDONLY | _O_TEXT);
    FILE* stream = (pipe_read_fd >= 0) ? _fdopen(pipe_read_fd, "r") : nullptr;
#else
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
#endif
    if (stream) {
        char line[2048];
        int persist_counter = 0;
        std::string current_stream_file = "";
        int64_t completed_streams_bytes = 0;
        int64_t last_stream_downloaded = 0;

        while (fgets(line, sizeof(line), stream)) {
            if (is_paused_ || !is_running_) {
                udm_kill_pid(ytdlp_pid_.load());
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
#ifdef _WIN32
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exit_code = 0;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    status = static_cast<int>(exit_code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
#else
    waitpid(pid, &status, 0);
#endif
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

#ifdef _WIN32
    bool proc_ok = (status == 0);
#else
    bool proc_ok = (WIFEXITED(status) && WEXITSTATUS(status) == 0);
#endif
    if (proc_ok && file_exists) {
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
    (void)worker_idx;
    // Segment splitting disabled: preserving warm persistent TCP connections prevents
    // connection abort cascades and maintains steady 100+ MB/s line-rate throughput.
    return -1;
}

void DownloadTask::download_segment(int segment_idx, int64_t start, int64_t end, const std::string& iface_name, void*& persistent_curl_ptr, int shared_fd) {
    if (!is_running_ || is_paused_ || shared_fd < 0) {
        return;
    }

    if (end > 0 && start > end) {
        std::lock_guard<std::mutex> lock(segments_mutex_);
        if (segment_idx < static_cast<int>(segments_.size())) {
            segments_[segment_idx].status = "done";
        }
        return;
    }

    CURL* curl = reinterpret_cast<CURL*>(persistent_curl_ptr);
    if (!curl) {
        curl = curl_easy_init();
        persistent_curl_ptr = curl;
    }
    if (!curl) {
        std::lock_guard<std::mutex> lock(segments_mutex_);
        if (segment_idx < static_cast<int>(segments_.size())) {
            segments_[segment_idx].status = "waiting";
        }
        return;
    }

    WriteContext ctx{
        .fd = shared_fd,
        .current_offset = start,
        .total_downloaded = &total_downloaded_,
        .segment = nullptr,
        .segment_mutex = &segments_mutex_,
        .is_paused = &is_paused_,
        .is_running = &is_running_,
        .curl = curl,
        .buffer = {},
        .buffer_start_offset = start,
        .uncommitted_segment_bytes = 0
    };

    {
        std::lock_guard<std::mutex> lock(segments_mutex_);
        if (segment_idx < static_cast<int>(segments_.size())) {
            ctx.segment = &segments_[segment_idx];
        }
    }

    // High-performance socket & protocol options matching IDM / aria2
    curl_easy_setopt(curl, CURLOPT_BUFFERSIZE, 1048576L); // 1 MB socket buffer
    curl_easy_setopt(curl, CURLOPT_TCP_NODELAY, 1L);     // Disable Nagle's algorithm for zero packet delay
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPALIVE, 1L);   // Persistent TCP Keep-Alive
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPIDLE, 30L);
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPINTVL, 15L);
    curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1); // Independent TCP sockets avoid HTTP/2 per-connection flow-control throttling
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_UNRESTRICTED_AUTH, 1L);
    curl_easy_setopt(curl, CURLOPT_COOKIEFILE, "");
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);

    // Anti-stall watchdog: kill connection only if truly stalled (< 1 KB/s for 25 seconds)
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1024L); // 1 KB/s
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 25L);     // 25 seconds

    curl_easy_setopt(curl, CURLOPT_URL, record_.source_url.c_str());
#ifdef _WIN32
    curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, CURLSSLOPT_NATIVE_CA);
#endif
    curl_easy_setopt(curl, CURLOPT_USERAGENT, user_agent_.empty() ? BROWSER_USER_AGENT : user_agent_.c_str());
    if (!cookies_.empty()) {
        curl_easy_setopt(curl, CURLOPT_COOKIE, cookies_.c_str());
    }
    if (!referer_.empty()) {
        curl_easy_setopt(curl, CURLOPT_REFERER, referer_.c_str());
    }
    struct curl_slist* http_headers = nullptr;
    if (record_.source_url.find("googlevideo") != std::string::npos || record_.source_url.find("youtube") != std::string::npos || record_.source_url.find("videoplayback") != std::string::npos) {
        curl_easy_setopt(curl, CURLOPT_REFERER, "https://www.youtube.com/");
        http_headers = curl_slist_append(http_headers, "Origin: https://www.youtube.com");
        http_headers = curl_slist_append(http_headers, "Sec-Fetch-Mode: cors");
        http_headers = curl_slist_append(http_headers, "Sec-Fetch-Site: cross-site");
        http_headers = curl_slist_append(http_headers, "Sec-Fetch-Dest: video");
        http_headers = curl_slist_append(http_headers, "Accept: */*");
    } else {
        std::string chrome_ver = extract_chrome_major_version(user_agent_.empty() ? BROWSER_USER_AGENT : user_agent_);
        std::string sec_ch_ua = "\"Google Chrome\";v=\"" + chrome_ver + "\", \"Chromium\";v=\"" + chrome_ver + "\", \"Not_A Brand\";v=\"24\"";
        http_headers = curl_slist_append(http_headers, ("Sec-CH-UA: " + sec_ch_ua).c_str());
        http_headers = curl_slist_append(http_headers, "Sec-CH-UA-Mobile: ?0");
#ifdef _WIN32
        http_headers = curl_slist_append(http_headers, "Sec-CH-UA-Platform: \"Windows\"");
#else
        http_headers = curl_slist_append(http_headers, "Sec-CH-UA-Platform: \"macOS\"");
#endif
        http_headers = curl_slist_append(http_headers, "Upgrade-Insecure-Requests: 1");
        http_headers = curl_slist_append(http_headers, "Accept: text/html,application/xhtml+xml,application/xml;q=0.9,image/avif,image/webp,image/apng,*/*;q=0.8,application/signed-exchange;v=b3;q=0.7");
        http_headers = curl_slist_append(http_headers, "Accept-Language: en-US,en;q=0.9");
        http_headers = curl_slist_append(http_headers, "Sec-Fetch-Site: cross-site");
        http_headers = curl_slist_append(http_headers, "Sec-Fetch-Mode: navigate");
        http_headers = curl_slist_append(http_headers, "Sec-Fetch-Dest: document");
        http_headers = curl_slist_append(http_headers, "Sec-Fetch-User: ?1");
    }
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, http_headers);
    curl_easy_setopt(curl, CURLOPT_SSL_CIPHER_LIST, "TLS_AES_128_GCM_SHA256:TLS_AES_256_GCM_SHA384:TLS_CHACHA20_POLY1305_SHA256:ECDHE-ECDSA-AES128-GCM-SHA256:ECDHE-RSA-AES128-GCM-SHA256:ECDHE-ECDSA-AES256-GCM-SHA384:ECDHE-RSA-AES256-GCM-SHA384:ECDHE-ECDSA-CHACHA20-POLY1305:ECDHE-RSA-CHACHA20-POLY1305");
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

    int64_t seg_cap = 0;
    int64_t dl_bytes = 0;
    {
        std::lock_guard<std::mutex> lock(segments_mutex_);
        if (segment_idx < static_cast<int>(segments_.size())) {
            seg_cap = (segments_[segment_idx].end_byte > 0) ? (segments_[segment_idx].end_byte - segments_[segment_idx].start_byte + 1) : record_.total_size;
            dl_bytes = segments_[segment_idx].downloaded_bytes;
        }
    }

    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    if (http_code > 0) {
        last_http_code_ = static_cast<int>(http_code);
    }
    char* eff_url = nullptr;
    curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &eff_url);
    bool redirected_to_login = false;
    if (eff_url) {
        std::string eff_str = eff_url;
        if ((eff_str.find("accounts.google.com") != std::string::npos || eff_str.find("/login") != std::string::npos || eff_str.find("/signin") != std::string::npos) &&
            record_.source_url.find("accounts.google.com") == std::string::npos && record_.source_url.find("/login") == std::string::npos) {
            redirected_to_login = true;
        }
    }

    // Detect servers that ignore Range: headers and return 200 OK for non-zero offsets
    if (http_code == 200 && start > 0) {
        supports_ranges_ = false;
    }

    bool http_failed = (http_code >= 400 || redirected_to_login);
    if (ctx.bytes_written_this_call > 0) {
        consecutive_auth_errors_ = 0;
    } else if (http_code == 403 || http_code == 401 || http_code == 404 || http_code == 410 || redirected_to_login) {
        fatal_auth_errors_.fetch_add(1);
        consecutive_auth_errors_.fetch_add(1);
    }

    bool segment_succeeded = false;
    if (seg_cap > 0 && dl_bytes >= seg_cap) {
        segment_succeeded = true;
    } else if (res == CURLE_OK && !supports_ranges_ && dl_bytes > 0) {
        segment_succeeded = true;
    } else if (res == CURLE_OK && end <= 0) {
        segment_succeeded = true;
    }

    // Preserve the warm TCP socket / connection handle across sequential pieces!
    // Only recycle handle on actual transport network failures.
    if (!segment_succeeded && (res != CURLE_OK || http_failed)) {
        curl_easy_cleanup(curl);
        curl = curl_easy_init();
        persistent_curl_ptr = curl;
    }

    {
        std::lock_guard<std::mutex> lock(segments_mutex_);
        if (segment_idx < static_cast<int>(segments_.size())) {
            if (is_paused_ || !is_running_) {
                segments_[segment_idx].status = "paused";
            } else if (segment_succeeded) {
                segments_[segment_idx].status = "done";
            } else if (consecutive_auth_errors_.load() >= 8) {
                segments_[segment_idx].status = "error";
            } else {
                if (!supports_ranges_) {
                    // Single-stream retry must restart from offset 0 since Range is unsupported
                    segments_[segment_idx].downloaded_bytes = 0;
                    total_downloaded_ = 0;
                }
                segments_[segment_idx].status = "waiting";
            }
        }
    }
}

} // namespace turbobond
