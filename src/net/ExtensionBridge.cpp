#include "ExtensionBridge.hpp"
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
static inline void udm_close_socket(intptr_t s) { closesocket(static_cast<SOCKET>(s)); }
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
static inline void udm_close_socket(intptr_t s) { close(static_cast<int>(s)); }
#endif
#include <cstring>
#include <iostream>
#include <sstream>
#include <filesystem>

namespace turbobond {

static std::string to_lower_ascii(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static std::string trim_ascii(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

static std::string extract_header_val(const std::string& raw_headers, const std::string& header_name) {
    std::string lower_headers = to_lower_ascii(raw_headers);
    std::string needle = "\r\n" + to_lower_ascii(header_name) + ":";
    size_t pos = lower_headers.find(needle);
    if (pos == std::string::npos) return "";
    size_t val_start = pos + needle.size();
    size_t line_end = raw_headers.find("\r\n", val_start);
    if (line_end == std::string::npos) line_end = raw_headers.size();
    return trim_ascii(raw_headers.substr(val_start, line_end - val_start));
}

bool ExtensionBridge::is_allowed_origin(const std::string& origin) {
    if (origin.empty()) return false;
    std::string lower = to_lower_ascii(trim_ascii(origin));
    if (lower.rfind("chrome-extension://", 0) == 0 && lower.size() > 19) return true;
    if (lower.rfind("moz-extension://", 0) == 0 && lower.size() > 16) return true;
    if (lower == "http://127.0.0.1" || lower.rfind("http://127.0.0.1:", 0) == 0) return true;
    if (lower == "http://localhost" || lower.rfind("http://localhost:", 0) == 0) return true;
    return false;
}

bool ExtensionBridge::is_allowed_url_scheme(const std::string& url) {
    std::string lower = to_lower_ascii(trim_ascii(url));
    return lower.rfind("http://", 0) == 0 ||
           lower.rfind("https://", 0) == 0 ||
           lower.rfind("magnet:", 0) == 0;
}

std::string ExtensionBridge::sanitize_destination_dir(const std::string& raw_dir) {
    std::string trimmed = trim_ascii(raw_dir);
    if (trimmed.empty()) return "";
    if (trimmed.find("..") != std::string::npos) return "";
    std::error_code ec;
    std::filesystem::path p(trimmed);
    if (!p.is_absolute()) return "";
    std::filesystem::path canonical = std::filesystem::weakly_canonical(p, ec);
    if (ec) return "";
    std::string canon_str = canonical.string();
#ifdef _WIN32
    std::string lower_canon = to_lower_ascii(canon_str);
    static const char* kWinProtected[] = {
        "c:\\windows", "c:/windows", "c:\\program files", "c:/program files"
    };
    for (const char* prefix : kWinProtected) {
        std::string pref(prefix);
        if (lower_canon == pref || lower_canon.rfind(pref + "\\", 0) == 0 || lower_canon.rfind(pref + "/", 0) == 0) {
            return "";
        }
    }
#else
    static const char* kProtectedPrefixes[] = {
        "/System", "/Library", "/usr", "/bin", "/sbin", "/etc", "/private/etc", "/var/root"
    };
    for (const char* prefix : kProtectedPrefixes) {
        std::string pref(prefix);
        if (canon_str == pref || canon_str.rfind(pref + "/", 0) == 0) {
            return "";
        }
    }
#endif
    return canon_str;
}

static std::string extract_json_val(const std::string& src, const std::string& key) {
    std::string needle = "\"" + key + "\"";
    size_t pos = src.find(needle);
    if (pos == std::string::npos) return "";
    size_t colon = src.find(':', pos + needle.length());
    if (colon == std::string::npos) return "";
    size_t start_quote = src.find('"', colon);
    if (start_quote == std::string::npos) return "";
    
    std::string val;
    bool escaped = false;
    for (size_t i = start_quote + 1; i < src.length(); ++i) {
        char c = src[i];
        if (escaped) {
            if (c == '"') val += '"';
            else if (c == '\\') val += '\\';
            else if (c == '/') val += '/';
            else if (c == 'n') val += '\n';
            else if (c == 'r') val += '\r';
            else if (c == 't') val += '\t';
            else { val += '\\'; val += c; }
            escaped = false;
        } else if (c == '\\') {
            escaped = true;
        } else if (c == '"') {
            break;
        } else {
            val += c;
        }
    }
    return val;
}

static int64_t extract_json_num(const std::string& src, const std::string& key) {
    std::string needle = "\"" + key + "\"";
    size_t pos = src.find(needle);
    if (pos == std::string::npos) return 0;
    size_t colon = src.find(':', pos + needle.length());
    if (colon == std::string::npos) return 0;
    size_t start = src.find_first_not_of(" \t\r\n\"", colon + 1);
    if (start == std::string::npos) return 0;
    size_t end = src.find_first_of(",}\" \t\r\n", start);
    std::string num_str = (end == std::string::npos) ? src.substr(start) : src.substr(start, end - start);
    try {
        return std::stoll(num_str);
    } catch (...) {
        return 0;
    }
}

ExtensionBridge::ExtensionBridge(std::shared_ptr<Orchestrator> orchestrator, int port)
    : orchestrator_(std::move(orchestrator)), port_(port) {}

ExtensionBridge::~ExtensionBridge() {
    stop();
}

bool ExtensionBridge::start() {
#ifdef _WIN32
    WSADATA wsa_data{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
        std::cerr << "[BRIDGE ERROR] WSAStartup failed" << std::endl;
        return false;
    }
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET) {
        std::cerr << "[BRIDGE ERROR] Cannot create socket" << std::endl;
        return false;
    }
    server_fd_ = static_cast<intptr_t>(s);
    const char opt = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
#else
    server_fd_ = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd_ < 0) {
        std::cerr << "[BRIDGE ERROR] Cannot create socket" << std::endl;
        return false;
    }

    int opt = 1;
    setsockopt(static_cast<int>(server_fd_), SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
#endif

    struct sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = inet_addr("127.0.0.1"); // bind strictly to localhost for security
    address.sin_port = htons(static_cast<uint16_t>(port_));

    if (bind(server_fd_, (struct sockaddr*)&address, sizeof(address)) < 0) {
        std::cerr << "[BRIDGE ERROR] Bind failed on port " << port_ << std::endl;
        udm_close_socket(server_fd_);
        server_fd_ = -1;
        return false;
    }

    if (listen(server_fd_, 10) < 0) {
        std::cerr << "[BRIDGE ERROR] Listen failed" << std::endl;
        udm_close_socket(server_fd_);
        server_fd_ = -1;
        return false;
    }

    is_running_ = true;
    std::cout << "[BRIDGE] Listening for browser extension on http://127.0.0.1:" << port_ << std::endl;

    server_thread_ = std::thread([this]() {
        server_loop();
    });

    return true;
}

void ExtensionBridge::stop() {
    if (is_running_) {
        is_running_ = false;
        if (server_fd_ >= 0) {
            udm_close_socket(server_fd_);
            server_fd_ = -1;
        }
        if (server_thread_.joinable()) {
            server_thread_.join();
        }
#ifdef _WIN32
        WSACleanup();
#endif
    }
}

void ExtensionBridge::server_loop() {
    while (is_running_) {
        struct sockaddr_in client_addr{};
        socklen_t addr_len = sizeof(client_addr);
        intptr_t client_fd = static_cast<intptr_t>(accept(server_fd_, (struct sockaddr*)&client_addr, &addr_len));
        if (client_fd < 0) {
            if (!is_running_) break;
            continue;
        }

        handle_client(client_fd);
        udm_close_socket(client_fd);
    }
}

void ExtensionBridge::handle_client(intptr_t client_fd) {
    std::string request;
    char chunk[4096];
    size_t expected_total_len = 0;
    bool headers_parsed = false;

    // Read headers first, then full body if Content-Length specified
    while (true) {
#ifdef _WIN32
        int n = recv(static_cast<SOCKET>(client_fd), chunk, sizeof(chunk), 0);
#else
        ssize_t n = read(static_cast<int>(client_fd), chunk, sizeof(chunk));
#endif
        if (n <= 0) break;
        request.append(chunk, static_cast<size_t>(n));

        if (!headers_parsed) {
            size_t header_end = request.find("\r\n\r\n");
            if (header_end != std::string::npos) {
                headers_parsed = true;
                std::string lower_req = request;
                for (auto& c : lower_req) c = std::tolower(c);
                size_t cl_pos = lower_req.find("content-length:");
                if (cl_pos != std::string::npos) {
                    size_t end_cl = lower_req.find("\r\n", cl_pos);
                    std::string cl_val = lower_req.substr(cl_pos + 15, end_cl - cl_pos - 15);
                    try {
                        size_t clen = std::stoull(cl_val);
                        expected_total_len = header_end + 4 + clen;
                    } catch (...) {}
                } else {
                    expected_total_len = header_end + 4;
                }
            }
        }

        if (headers_parsed && request.length() >= expected_total_len) {
            break;
        }
    }
    if (request.empty()) return;

    std::istringstream req_stream(request);
    std::string method, path, version;
    req_stream >> method >> path >> version;

    size_t hdr_end = request.find("\r\n\r\n");
    std::string raw_headers = (hdr_end != std::string::npos) ? request.substr(0, hdr_end) : request;
    std::string origin = extract_header_val(raw_headers, "Origin");
    bool has_origin = !origin.empty();
    bool origin_allowed = has_origin && is_allowed_origin(origin);

    std::string response_body;
    std::string status_line = "HTTP/1.1 200 OK";

    // Handle CORS pre-flight
    if (method == "OPTIONS") {
        if (has_origin && !origin_allowed) {
            std::string forbid_res =
                "HTTP/1.1 403 Forbidden\r\n"
                "Content-Length: 0\r\n\r\n";
            send(client_fd, forbid_res.c_str(), forbid_res.length(), 0);
            return;
        }
        std::ostringstream cors_res;
        cors_res << "HTTP/1.1 204 No Content\r\n";
        if (origin_allowed) {
            cors_res << "Access-Control-Allow-Origin: " << origin << "\r\n"
                     << "Vary: Origin\r\n";
        }
        cors_res << "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
                 << "Access-Control-Allow-Headers: Content-Type, X-Stream-EOF, X-Total-Size, Authorization\r\n"
                 << "Access-Control-Allow-Private-Network: true\r\n"
                 << "Content-Length: 0\r\n\r\n";
        std::string cors_str = cors_res.str();
        send(client_fd, cors_str.c_str(), cors_str.length(), 0);
        return;
    }

    if (has_origin && !origin_allowed) {
        std::string forbid_body = "{\"error\":\"Forbidden origin\"}";
        std::ostringstream forbid_res;
        forbid_res << "HTTP/1.1 403 Forbidden\r\n"
                   << "Content-Type: application/json\r\n"
                   << "Content-Length: " << forbid_body.length() << "\r\n\r\n"
                   << forbid_body;
        std::string forbid_str = forbid_res.str();
        send(client_fd, forbid_str.c_str(), forbid_str.length(), 0);
        return;
    }

    if (path == "/health" || path == "/settings" || path == "/info" || path == "/status") {
        auto settings = orchestrator_->get_settings();
        auto bypassed = orchestrator_->get_bypassed_urls();
        std::ostringstream json;
        json << "{"
             << "\"status\":\"ok\","
             << "\"app\":\"Universal Download Manager\","
             << "\"short_name\":\"UDM\","
             << "\"version\":\"2.2.9\","
             << "\"capture_file_types\":\"" << settings.capture_file_types << "\","
             << "\"bypassed_urls\":[";
        for (size_t i = 0; i < bypassed.size(); ++i) {
            std::string esc = bypassed[i];
            std::string clean_esc;
            for (char c : esc) {
                if (c == '"') clean_esc += "\\\"";
                else if (c == '\\') clean_esc += "\\\\";
                else clean_esc += c;
            }
            json << "\"" << clean_esc << "\"";
            if (i + 1 < bypassed.size()) json << ",";
        }
        json << "]}";
        response_body = json.str();
    } else if (path == "/bypass-url" && method == "POST") {
        size_t body_pos = request.find("\r\n\r\n");
        std::string body = (body_pos != std::string::npos) ? request.substr(body_pos + 4) : "";
        std::string url = extract_json_val(body, "url");
        if (!url.empty() && is_allowed_url_scheme(url)) {
            orchestrator_->add_bypassed_url(url);
            response_body = "{\"success\":true}";
        } else {
            status_line = "HTTP/1.1 400 Bad Request";
            response_body = "{\"error\":\"Missing or invalid url\"}";
        }
    } else if (path.rfind("/is-bypassed", 0) == 0 && method == "GET") {
        size_t q = path.find("url=");
        std::string url = (q != std::string::npos) ? path.substr(q + 4) : "";
        if (!url.empty()) {
            url = Orchestrator::url_decode(url);
            bool is_bypassed = orchestrator_->is_url_bypassed(url);
            response_body = std::string("{\"bypassed\":") + (is_bypassed ? "true" : "false") + "}";
        } else {
            response_body = "{\"bypassed\":false}";
        }
    } else if (path == "/downloads" && method == "GET") {
        auto dls = orchestrator_->get_all_downloads();
        std::ostringstream json;
        json << "[";
        for (size_t i = 0; i < dls.size(); ++i) {
            const auto& d = dls[i];
            json << "{"
                 << "\"id\":\"" << d.id << "\","
                 << "\"filename\":\"" << d.filename << "\","
                 << "\"source_url\":\"" << d.source_url << "\","
                 << "\"destination_dir\":\"" << d.destination_dir << "\","
                 << "\"total_size\":" << d.total_size << ","
                 << "\"downloaded_size\":" << d.downloaded_size << ","
                 << "\"status\":\"" << d.status << "\","
                 << "\"progress\":" << d.progress << ","
                 << "\"speed_bps\":" << d.speed_bps << ","
                 << "\"created_at\":\"" << d.created_at << "\""
                 << "}";
            if (i + 1 < dls.size()) json << ",";
        }
        json << "]";
        response_body = json.str();
    } else if ((path == "/add-download" || path == "/downloads" || path == "/add-torrent") && method == "POST") {
        // Find body in HTTP request
        size_t body_pos = request.find("\r\n\r\n");
        std::string body = (body_pos != std::string::npos) ? request.substr(body_pos + 4) : "";

        std::string url = extract_json_val(body, "url");
        if (url.empty()) url = extract_json_val(body, "torrentId");
        std::string raw_filename = extract_json_val(body, "filename");
        if (!raw_filename.empty()) {
            raw_filename = Orchestrator::url_decode(raw_filename);
        }
        // Security check: strictly sanitize against directory traversal
        std::string filename = std::filesystem::path(raw_filename).filename().string();
        std::string page_url = extract_json_val(body, "pageUrl");
        if (page_url.empty()) page_url = extract_json_val(body, "referer");
        
        if (!page_url.empty()) {
            std::string lower_page = page_url;
            for (auto& c : lower_page) c = std::tolower(c);
            auto settings = orchestrator_->get_settings();
            std::stringstream ss(settings.streaming_domains);
            std::string d;
            bool is_streaming_site = false;
            while (std::getline(ss, d, ',')) {
                while (!d.empty() && std::isspace(static_cast<unsigned char>(d.front()))) d.erase(d.begin());
                while (!d.empty() && std::isspace(static_cast<unsigned char>(d.back()))) d.pop_back();
                for (auto& c : d) c = std::tolower(c);
                if (!d.empty() && lower_page.find(d) != std::string::npos) {
                    is_streaming_site = true;
                    break;
                }
            }
            if (is_streaming_site && (url.find("googlevideo.com") != std::string::npos ||
                                      url.find("videoplayback") != std::string::npos ||
                                      url.find(".m3u8") != std::string::npos ||
                                      url.find(".mpd") != std::string::npos ||
                                      url.rfind("blob:", 0) == 0 ||
                                      url.empty())) {
                url = page_url;
            }
        }

        int64_t size_bytes = extract_json_num(body, "sizeBytes");
        if (size_bytes <= 0) size_bytes = extract_json_num(body, "total_size");

        bool stream_tunnel = (body.find("\"stream_tunnel\":true") != std::string::npos ||
                              body.find("\"stream_tunnel\": true") != std::string::npos ||
                              body.find("\"streamTunnel\":true") != std::string::npos ||
                              body.find("\"streamTunnel\": true") != std::string::npos);

        std::string cookies = extract_json_val(body, "cookies");
        std::string user_agent = extract_json_val(body, "userAgent");
        std::string referer = extract_json_val(body, "referer");
        if (referer.empty()) referer = page_url;
        std::string raw_dest_dir = extract_json_val(body, "destination_dir");
        std::string dest_dir;
        bool invalid_dest_dir = false;
        if (!raw_dest_dir.empty()) {
            dest_dir = sanitize_destination_dir(raw_dest_dir);
            if (dest_dir.empty()) {
                invalid_dest_dir = true;
            }
        }

        if (invalid_dest_dir) {
            status_line = "HTTP/1.1 400 Bad Request";
            response_body = "{\"error\":\"Invalid or protected destination_dir\"}";
        } else if (!url.empty()) {
            if (!is_allowed_url_scheme(url)) {
                status_line = "HTTP/1.1 400 Bad Request";
                response_body = "{\"error\":\"Unsupported or unsafe URL scheme\"}";
            } else if (orchestrator_->is_url_bypassed(url)) {
                std::cout << "[UDM Bridge] URL is bypassed by user request: " << url << ". Allowing native browser download." << std::endl;
                response_body = "{\"success\":false,\"fallback_to_browser\":true,\"bypassed\":true}";
            } else {
                std::string new_id = orchestrator_->add_download(url, filename, dest_dir, size_bytes, cookies, user_agent, referer);
                auto task = orchestrator_->get_task(new_id);
                if (task) {
                    if (stream_tunnel) {
                        task->set_stream_tunnel(true);
                    } else if (task->get_last_http_code() == 0 && !task->is_running()) {
                        task->set_probing(true);
                        task->probe_remote_file();
                        task->set_probing(false);
                    }
                }
                response_body = "{\"success\":true,\"id\":\"" + new_id + "\",\"stream_tunnel\":" + (stream_tunnel ? "true" : "false") + "}";
            }
        } else {
            status_line = "HTTP/1.1 400 Bad Request";
            response_body = "{\"error\":\"Missing URL or torrentId\"}";
        }
    } else if (path.rfind("/stream-chunk", 0) == 0 && method == "POST") {
        size_t body_pos = request.find("\r\n\r\n");
        const char* body_data = (body_pos != std::string::npos) ? (request.data() + body_pos + 4) : nullptr;
        size_t body_len = (body_pos != std::string::npos) ? (request.size() - body_pos - 4) : 0;

        std::string id, eof_str, total_str, error_str;
        size_t q_pos = path.find('?');
        if (q_pos != std::string::npos) {
            std::string q = path.substr(q_pos + 1);
            std::istringstream qss(q);
            std::string pair;
            while (std::getline(qss, pair, '&')) {
                size_t eq = pair.find('=');
                if (eq != std::string::npos) {
                    std::string k = pair.substr(0, eq);
                    std::string v = pair.substr(eq + 1);
                    if (k == "id") id = v;
                    else if (k == "eof") eof_str = v;
                    else if (k == "total") total_str = v;
                    else if (k == "error") error_str = v;
                }
            }
        }
        bool is_eof = (eof_str == "1" || eof_str == "true");
        bool is_error = (error_str == "1" || error_str == "true");
        int64_t total_size = -1;
        if (!total_str.empty()) {
            try {
                total_size = std::stoll(total_str);
            } catch (...) {
                total_size = -1;
            }
        }

        if (is_error && !id.empty() && orchestrator_) {
            auto task = orchestrator_->get_task(id);
            if (task) {
                task->cancel();
            }
            response_body = "{\"success\":false,\"error\":\"stream aborted\"}";
        } else {
            bool ok = false;
            if (!id.empty() && orchestrator_) {
                ok = orchestrator_->write_stream_chunk(id, body_data, body_len, -1, is_eof, total_size);
            }
            if (ok) {
                response_body = "{\"success\":true}";
            } else {
                status_line = "HTTP/1.1 400 Bad Request";
                response_body = "{\"error\":\"Failed to write stream chunk or unknown task\"}";
            }
        }
    } else if (path == "/pause" && method == "POST") {
        size_t body_pos = request.find("\r\n\r\n");
        std::string body = (body_pos != std::string::npos) ? request.substr(body_pos + 4) : "";
        std::string id = extract_json_val(body, "id");
        if (!id.empty()) {
            orchestrator_->pause_download(id);
            response_body = "{\"success\":true}";
        } else {
            status_line = "HTTP/1.1 400 Bad Request";
            response_body = "{\"error\":\"Missing id\"}";
        }
    } else if (path == "/resume" && method == "POST") {
        size_t body_pos = request.find("\r\n\r\n");
        std::string body = (body_pos != std::string::npos) ? request.substr(body_pos + 4) : "";
        std::string id = extract_json_val(body, "id");
        if (!id.empty()) {
            orchestrator_->resume_download(id);
            response_body = "{\"success\":true}";
        } else {
            status_line = "HTTP/1.1 400 Bad Request";
            response_body = "{\"error\":\"Missing id\"}";
        }
    } else if (path == "/delete" && method == "POST") {
        size_t body_pos = request.find("\r\n\r\n");
        std::string body = (body_pos != std::string::npos) ? request.substr(body_pos + 4) : "";
        std::string id = extract_json_val(body, "id");
        std::string del_file_str = extract_json_val(body, "delete_file");
        bool del_file = (del_file_str == "true" || del_file_str == "1");
        if (!id.empty()) {
            orchestrator_->delete_download(id, del_file);
            response_body = "{\"success\":true}";
        } else {
            status_line = "HTTP/1.1 400 Bad Request";
            response_body = "{\"error\":\"Missing id\"}";
        }
    } else {
        status_line = "HTTP/1.1 404 Not Found";
        response_body = "{\"error\":\"Not Found\"}";
    }

    std::ostringstream http_res;
    http_res << status_line << "\r\n"
             << "Content-Type: application/json\r\n";
    if (origin_allowed) {
        http_res << "Access-Control-Allow-Origin: " << origin << "\r\n"
                 << "Vary: Origin\r\n";
    }
    http_res << "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
             << "Access-Control-Allow-Headers: Content-Type\r\n"
             << "Access-Control-Allow-Private-Network: true\r\n"
             << "Content-Length: " << response_body.length() << "\r\n\r\n"
             << response_body;

    std::string res_str = http_res.str();
#ifdef _WIN32
    send(static_cast<SOCKET>(client_fd), res_str.c_str(), static_cast<int>(res_str.length()), 0);
#else
    send(static_cast<int>(client_fd), res_str.c_str(), res_str.length(), 0);
#endif
}

} // namespace turbobond
