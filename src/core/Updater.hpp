#pragma once

#include <string>

namespace turbobond {

struct UpdateInfo {
    bool check_succeeded{false};
    bool update_available{false};
    std::string latest_version;
    std::string dmg_url;
    std::string ext_zip_url;
    std::string checksums_url;
    std::string release_notes;
    std::string error_message;
};

class Updater {
public:
    static constexpr const char* kCurrentVersion = "2.2.9";
    static constexpr const char* kReleasesApiUrl =
        "https://api.github.com/repos/barrybhullar/Universal-Download-Manager/releases/latest";

    static UpdateInfo check_for_updates(const std::string& current_version = kCurrentVersion);
    static bool download_and_verify_dmg(const UpdateInfo& info, const std::string& dest_dmg_path, std::string& out_error);
    static bool apply_macos_dmg_update(const std::string& dmg_path);

    // Managed yt-dlp, ffmpeg & browser extension auto-updater
    static std::string get_managed_bin_dir();
    static bool update_streaming_tools(bool force, std::string& out_summary);
    static bool update_browser_extension(const UpdateInfo& info, std::string& out_msg);

    // Pure helpers exposed for unit testing
    static int compare_versions(const std::string& a, const std::string& b);
    static std::string parse_sha256_for_file(const std::string& checksums_text, const std::string& filename);
    static std::string compute_file_sha256(const std::string& file_path);
};

} // namespace turbobond
