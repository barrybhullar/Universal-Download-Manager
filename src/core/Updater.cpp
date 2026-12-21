#include "Updater.hpp"

#include <curl/curl.h>
#include <openssl/evp.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <sstream>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#else
#include <unistd.h>
#include <sys/stat.h>
#endif
#include <vector>
#include <filesystem>
#include <chrono>
#include <cstdlib>

namespace turbobond {

namespace {

size_t write_string_cb(void* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* out = static_cast<std::string*>(userdata);
    out->append(static_cast<const char*>(ptr), size * nmemb);
    return size * nmemb;
}

size_t write_file_cb(void* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* fp = static_cast<std::ofstream*>(userdata);
    size_t bytes = size * nmemb;
    fp->write(static_cast<const char*>(ptr), static_cast<std::streamsize>(bytes));
    return fp->good() ? bytes : 0;
}

bool http_get_string(const std::string& url, std::string& out_body, std::string& out_err) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        out_err = "Failed to initialize libcurl";
        return false;
    }
    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Accept: application/vnd.github+json");

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
#ifdef _WIN32
    curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, CURLSSLOPT_NATIVE_CA);
#endif
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "UDM-Updater/2.2.0");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_string_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &out_body);

    CURLcode res = curl_easy_perform(curl);
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK) {
        out_err = curl_easy_strerror(res);
        return false;
    }
    if (http_code < 200 || http_code >= 300) {
        out_err = "HTTP status " + std::to_string(http_code);
        return false;
    }
    return true;
}

bool http_download_file(const std::string& url, const std::string& dest_path, std::string& out_err) {
    std::ofstream ofs(dest_path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        out_err = "Cannot open destination file: " + dest_path;
        return false;
    }

    CURL* curl = curl_easy_init();
    if (!curl) {
        out_err = "Failed to initialize libcurl";
        return false;
    }

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
#ifdef _WIN32
    curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, CURLSSLOPT_NATIVE_CA);
#endif
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "UDM-Updater/2.2.0");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 120L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_file_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ofs);

    CURLcode res = curl_easy_perform(curl);
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    curl_easy_cleanup(curl);
    ofs.close();

    if (res != CURLE_OK) {
        out_err = curl_easy_strerror(res);
        return false;
    }
    if (http_code < 200 || http_code >= 300) {
        out_err = "HTTP status " + std::to_string(http_code);
        return false;
    }
    return true;
}

std::string extract_json_string(const std::string& json, const std::string& key, size_t start_pos = 0) {
    std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle, start_pos);
    if (pos == std::string::npos) return "";
    size_t colon = json.find(':', pos + needle.size());
    if (colon == std::string::npos) return "";
    size_t q1 = json.find('"', colon + 1);
    if (q1 == std::string::npos) return "";

    std::string out;
    bool escaped = false;
    for (size_t i = q1 + 1; i < json.size(); ++i) {
        char c = json[i];
        if (escaped) {
            if (c == 'n') out += '\n';
            else if (c == 'r') out += '\r';
            else if (c == 't') out += '\t';
            else out += c;
            escaped = false;
        } else if (c == '\\') {
            escaped = true;
        } else if (c == '"') {
            return out;
        } else {
            out += c;
        }
    }
    return "";
}

std::vector<int> parse_semver(const std::string& v) {
    std::string s = v;
    if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.erase(0, 1);
    std::vector<int> parts;
    std::istringstream iss(s);
    std::string tok;
    while (std::getline(iss, tok, '.')) {
        int val = 0;
        for (char c : tok) {
            if (std::isdigit(static_cast<unsigned char>(c))) {
                val = val * 10 + (c - '0');
            } else {
                break;
            }
        }
        parts.push_back(val);
    }
    while (parts.size() < 3) parts.push_back(0);
    return parts;
}

} // namespace

int Updater::compare_versions(const std::string& a, const std::string& b) {
    auto pa = parse_semver(a);
    auto pb = parse_semver(b);
    size_t n = std::max(pa.size(), pb.size());
    pa.resize(n, 0);
    pb.resize(n, 0);
    for (size_t i = 0; i < n; ++i) {
        if (pa[i] < pb[i]) return -1;
        if (pa[i] > pb[i]) return 1;
    }
    return 0;
}

std::string Updater::parse_sha256_for_file(const std::string& checksums_text, const std::string& filename) {
    std::istringstream iss(checksums_text);
    std::string line;
    while (std::getline(iss, line)) {
        if (line.find(filename) == std::string::npos) continue;
        std::istringstream lss(line);
        std::string hash;
        lss >> hash;
        if (hash.size() == 64) {
            for (auto& c : hash) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return hash;
        }
    }
    return "";
}

std::string Updater::compute_file_sha256(const std::string& file_path) {
    std::ifstream ifs(file_path, std::ios::binary);
    if (!ifs.is_open()) return "";

    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (!ctx) return "";
    if (EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr) != 1) {
        EVP_MD_CTX_free(ctx);
        return "";
    }

    char buf[8192];
    while (ifs.good()) {
        ifs.read(buf, sizeof(buf));
        std::streamsize n = ifs.gcount();
        if (n > 0) {
            EVP_DigestUpdate(ctx, buf, static_cast<size_t>(n));
        }
    }

    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int digest_len = 0;
    EVP_DigestFinal_ex(ctx, digest, &digest_len);
    EVP_MD_CTX_free(ctx);

    std::ostringstream oss;
    oss << std::hex << std::setfill('0');
    for (unsigned int i = 0; i < digest_len; ++i) {
        oss << std::setw(2) << static_cast<int>(digest[i]);
    }
    return oss.str();
}

UpdateInfo Updater::check_for_updates(const std::string& current_version) {
    UpdateInfo info;
    std::string body;
    if (!http_get_string(kReleasesApiUrl, body, info.error_message)) {
        return info;
    }

    std::string tag = extract_json_string(body, "tag_name");
    if (tag.empty()) {
        info.error_message = "Release tag_name not found";
        return info;
    }
    if (tag[0] == 'v' || tag[0] == 'V') tag.erase(0, 1);

    info.check_succeeded = true;
    info.latest_version = tag;
    info.release_notes = extract_json_string(body, "body");
    info.update_available = (compare_versions(current_version, tag) < 0);

    // Find asset URLs in GitHub Release JSON
    size_t pos = 0;
    while ((pos = body.find("\"browser_download_url\"", pos)) != std::string::npos) {
        std::string url = extract_json_string(body, "browser_download_url", pos);
        if (url.find("UniversalDownloaderManager.dmg") != std::string::npos) {
            info.dmg_url = url;
        } else if (url.find("udm-extension.zip") != std::string::npos) {
            info.ext_zip_url = url;
        } else if (url.find("checksums.sha256") != std::string::npos) {
            info.checksums_url = url;
        }
        pos += 22;
    }
    return info;
}

bool Updater::download_and_verify_dmg(const UpdateInfo& info, const std::string& dest_dmg_path, std::string& out_error) {
    if (info.dmg_url.empty()) {
        out_error = "No DMG download URL in release";
        return false;
    }
    if (!http_download_file(info.dmg_url, dest_dmg_path, out_error)) {
        return false;
    }

    if (!info.checksums_url.empty()) {
        std::string checksums_txt;
        if (!http_get_string(info.checksums_url, checksums_txt, out_error)) {
            return false;
        }
        std::string expected = parse_sha256_for_file(checksums_txt, "UniversalDownloaderManager.dmg");
        if (!expected.empty()) {
            std::string actual = compute_file_sha256(dest_dmg_path);
            if (actual != expected) {
                out_error = "SHA-256 checksum mismatch";
                return false;
            }
        }
    }
    return true;
}

bool Updater::apply_macos_dmg_update(const std::string& dmg_path) {
#ifdef _WIN32
    HINSTANCE res = ShellExecuteA(nullptr, "open", dmg_path.c_str(), "/SILENT", nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<intptr_t>(res) > 32;
#else
    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        std::string cmd =
            "sleep 2; "
            "MNT=$(mktemp -d /tmp/udm_mnt.XXXXXX); "
            "if hdiutil attach \"" + dmg_path + "\" -mountpoint \"$MNT\" -nobrowse -quiet; then "
            "  rm -rf \"/Applications/Universal Download Manager.app\"; "
            "  ditto \"$MNT/Universal Download Manager.app\" \"/Applications/Universal Download Manager.app\"; "
            "  hdiutil detach \"$MNT\" -quiet || true; "
            "  rmdir \"$MNT\" 2>/dev/null || true; "
            "  open \"/Applications/Universal Download Manager.app\"; "
            "fi; "
            "rm -f \"" + dmg_path + "\"";
        execl("/bin/sh", "sh", "-c", cmd.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    return true;
#endif
}

std::string Updater::get_managed_bin_dir() {
#ifdef _WIN32
    const char* local_app = std::getenv("LOCALAPPDATA");
    std::string base = local_app ? std::string(local_app) : ".";
    return base + "\\Universal Download Manager\\bin";
#else
    const char* home = std::getenv("HOME");
    std::string base = home ? std::string(home) : "/tmp";
    return base + "/Library/Application Support/Universal Download Manager/bin";
#endif
}

bool Updater::update_streaming_tools(bool force, std::string& out_summary) {
    namespace fs = std::filesystem;
    std::string bin_dir = get_managed_bin_dir();
    std::error_code ec;
    fs::create_directories(bin_dir, ec);

    std::string stamp_path = bin_dir + "/.last_tools_update";
    if (!force && fs::exists(stamp_path, ec)) {
        auto ftime = fs::last_write_time(stamp_path, ec);
        if (!ec) {
            auto age = std::chrono::duration_cast<std::chrono::hours>(
                fs::file_time_type::clock::now() - ftime).count();
            if (age < 24) {
                out_summary = "Streaming tools checked within last 24h.";
                return true;
            }
        }
    }

    // 1. Update managed yt-dlp binary from official GitHub Releases
#ifdef _WIN32
    std::string ytdlp_dest = bin_dir + "\\yt-dlp.exe";
    std::string ytdlp_tmp = bin_dir + "\\yt-dlp.exe.tmp";
    const char* ytdlp_url = "https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe";
#else
    std::string ytdlp_dest = bin_dir + "/yt-dlp";
    std::string ytdlp_tmp = bin_dir + "/yt-dlp.tmp";
    const char* ytdlp_url = "https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_macos";
#endif
    std::string dl_err;
    bool ytdlp_ok = http_download_file(ytdlp_url, ytdlp_tmp, dl_err);
    if (ytdlp_ok && fs::exists(ytdlp_tmp, ec) && fs::file_size(ytdlp_tmp, ec) > 1000000) {
#ifndef _WIN32
        chmod(ytdlp_tmp.c_str(), 0755);
#endif
        fs::rename(ytdlp_tmp, ytdlp_dest, ec);
        out_summary = "yt-dlp updated to latest release";
    } else {
        fs::remove(ytdlp_tmp, ec);
        out_summary = "yt-dlp update skipped (" + dl_err + ")";
    }

#ifndef _WIN32
    // 2. If Homebrew is installed, also upgrade ffmpeg (and homebrew yt-dlp if present)
    if (access("/opt/homebrew/bin/brew", X_OK) == 0) {
        int rc = std::system("/opt/homebrew/bin/brew upgrade yt-dlp ffmpeg >/dev/null 2>&1 || true");
        (void)rc;
        out_summary += "; Homebrew ffmpeg/yt-dlp checked";
    } else if (access("/usr/local/bin/brew", X_OK) == 0) {
        int rc = std::system("/usr/local/bin/brew upgrade yt-dlp ffmpeg >/dev/null 2>&1 || true");
        (void)rc;
        out_summary += "; Homebrew ffmpeg/yt-dlp checked";
    }
#endif

    // Touch timestamp file
    std::ofstream stamp(stamp_path, std::ios::trunc);
    stamp << "ok\n";
    return ytdlp_ok;
}

static std::vector<std::string> find_udm_extension_dirs(const std::string& home) {
    namespace fs = std::filesystem;
    std::vector<std::string> results;
    std::error_code ec;

    auto check_dir = [&](const fs::path& dir) {
        fs::path mf = dir / "manifest.json";
        if (!fs::is_regular_file(mf, ec)) return;
        std::ifstream ifs(mf);
        std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        if (content.find("UDM - Universal Download Manager") != std::string::npos) {
            std::string canon = fs::weakly_canonical(dir, ec).string();
            if (!canon.empty() && std::find(results.begin(), results.end(), canon) == results.end()) {
                results.push_back(canon);
            }
        }
    };

    check_dir(fs::path(home) / "Downloads/UDM Downloads/Extension");

    const char* roots[] = { "Downloads", "Desktop", "Documents" };
    for (const char* r : roots) {
        fs::path root = fs::path(home) / r;
        if (!fs::is_directory(root, ec)) continue;
        fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
        for (fs::recursive_directory_iterator end; it != end; it.increment(ec)) {
            if (ec) { ec.clear(); continue; }
            if (it.depth() > 3) { it.disable_recursion_pending(); continue; }
            if (it->is_directory(ec)) {
                std::string name = it->path().filename().string();
                if (name == ".git" || name == "node_modules" || name == "build") {
                    it.disable_recursion_pending();
                    continue;
                }
                check_dir(it->path());
            }
        }
    }
    return results;
}

bool Updater::update_browser_extension(const UpdateInfo& info, std::string& out_msg) {
    namespace fs = std::filesystem;
    if (!info.check_succeeded || info.ext_zip_url.empty()) {
        return false;
    }
#ifdef _WIN32
    const char* home = std::getenv("USERPROFILE");
#else
    const char* home = std::getenv("HOME");
#endif
    if (!home) return false;

    auto ext_dirs = find_udm_extension_dirs(home);
    if (ext_dirs.empty()) {
        return false;
    }

    std::error_code ec;
    bool any_updated = false;
    std::string tmp_zip = (fs::temp_directory_path(ec) / "udm-extension-update.zip").string();
    bool zip_downloaded = false;

    for (const std::string& ext_dir : ext_dirs) {
        std::string manifest_path = ext_dir + "/manifest.json";
        std::ifstream ifs(manifest_path);
        std::string manifest_json((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        std::string cur_ver = extract_json_string(manifest_json, "version");
        if (cur_ver.empty() || compare_versions(cur_ver, info.latest_version) >= 0) {
            continue;
        }

        if (!zip_downloaded) {
            std::string dl_err;
            if (!http_download_file(info.ext_zip_url, tmp_zip, dl_err)) {
                fs::remove(tmp_zip, ec);
                return false;
            }
            if (!info.checksums_url.empty()) {
                std::string sums_txt, sum_err;
                if (http_get_string(info.checksums_url, sums_txt, sum_err)) {
                    std::string expected = parse_sha256_for_file(sums_txt, "udm-extension.zip");
                    if (!expected.empty() && compute_file_sha256(tmp_zip) != expected) {
                        fs::remove(tmp_zip, ec);
                        return false;
                    }
                }
            }
            zip_downloaded = true;
        }

#ifdef _WIN32
        std::string cmd = "powershell -NoProfile -Command \"Expand-Archive -Path '" + tmp_zip + "' -DestinationPath '" + ext_dir + "' -Force\" >nul 2>&1";
#else
        std::string cmd = "/usr/bin/unzip -oq \"" + tmp_zip + "\" -d \"" + ext_dir + "\" >/dev/null 2>&1";
#endif
        if (std::system(cmd.c_str()) == 0) {
            any_updated = true;
        }
    }

    if (zip_downloaded) {
        fs::remove(tmp_zip, ec);
    }
    if (any_updated) {
        out_msg = "Browser extension auto-updated to v" + info.latest_version +
                  " (restart browser or click Reload once if upgrading from an older extension)";
        return true;
    }
    return false;
}

} // namespace turbobond
