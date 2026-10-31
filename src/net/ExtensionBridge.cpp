#include "ExtensionBridge.hpp"
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstring>
#include <iostream>
#include <sstream>
#include <filesystem>

namespace turbobond {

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
    server_fd_ = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd_ < 0) {
        std::cerr << "[BRIDGE ERROR] Cannot create socket" << std::endl;
        return false;
    }

    int opt = 1;
    setsockopt(server_fd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = inet_addr("127.0.0.1"); // bind strictly to localhost for security
    address.sin_port = htons(port_);

    if (bind(server_fd_, (struct sockaddr*)&address, sizeof(address)) < 0) {
        std::cerr << "[BRIDGE ERROR] Bind failed on port " << port_ << std::endl;
        close(server_fd_);
        server_fd_ = -1;
        return false;
    }

    if (listen(server_fd_, 10) < 0) {
        std::cerr << "[BRIDGE ERROR] Listen failed" << std::endl;
        close(server_fd_);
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
            close(server_fd_);
            server_fd_ = -1;
        }
        if (server_thread_.joinable()) {
            server_thread_.join();
        }
    }
}

void ExtensionBridge::server_loop() {
    while (is_running_) {
        struct sockaddr_in client_addr{};
        socklen_t addr_len = sizeof(client_addr);
        int client_fd = accept(server_fd_, (struct sockaddr*)&client_addr, &addr_len);
        if (client_fd < 0) {
            if (!is_running_) break;
            continue;
        }

        handle_client(client_fd);
        close(client_fd);
    }
}

void ExtensionBridge::handle_client(int client_fd) {
    std::string request;
    char chunk[4096];
    size_t expected_total_len = 0;
    bool headers_parsed = false;

    // Read headers first, then full body if Content-Length specified
    while (true) {
        ssize_t n = read(client_fd, chunk, sizeof(chunk));
        if (n <= 0) break;
        request.append(chunk, n);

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

    std::string response_body;
    std::string status_line = "HTTP/1.1 200 OK";

    // Handle CORS pre-flight
    if (method == "OPTIONS") {
        std::string cors_res = 
            "HTTP/1.1 204 No Content\r\n"
            "Access-Control-Allow-Origin: *\r\n"
            "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
            "Access-Control-Allow-Headers: Content-Type, X-Stream-EOF, X-Total-Size, Authorization, *\r\n"
            "Access-Control-Allow-Private-Network: true\r\n"
            "Content-Length: 0\r\n\r\n";
        send(client_fd, cors_res.c_str(), cors_res.length(), 0);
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
             << "\"version\":\"2.0\","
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
        if (!url.empty()) {
            orchestrator_->add_bypassed_url(url);
            response_body = "{\"success\":true}";
        } else {
            status_line = "HTTP/1.1 400 Bad Request";
            response_body = "{\"error\":\"Missing url\"}";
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

        if (!url.empty()) {
            if (orchestrator_->is_url_bypassed(url)) {
                std::cout << "[UDM Bridge] URL is bypassed by user request: " << url << ". Allowing native browser download." << std::endl;
                response_body = "{\"success\":false,\"fallback_to_browser\":true,\"bypassed\":true}";
            } else {
                std::string new_id = orchestrator_->add_download(url, filename, "", size_bytes, cookies, user_agent, referer);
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
        int64_t total_size = total_str.empty() ? -1 : std::stoll(total_str);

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
             << "Content-Type: application/json\r\n"
             << "Access-Control-Allow-Origin: *\r\n"
             << "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
             << "Access-Control-Allow-Headers: Content-Type\r\n"
             << "Access-Control-Allow-Private-Network: true\r\n"
             << "Content-Length: " << response_body.length() << "\r\n\r\n"
             << response_body;

    std::string res_str = http_res.str();
    send(client_fd, res_str.c_str(), res_str.length(), 0);
}

} // namespace turbobond
