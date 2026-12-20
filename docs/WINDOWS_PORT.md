# Windows PC Port & Zero-Server Auto-Update Specification

## 1. Current Portability Audit
| Component | Status | Windows Requirement |
| :--- | :--- | :--- |
| `src/core/DownloadTask.cpp` | ~95% Portable | Ensure file handles close before `std::filesystem::rename()` (Windows locks open files) |
| `src/core/Orchestrator.cpp` | ~95% Portable | Normalize `\` vs `/` path separators with `std::filesystem::path` |
| `src/core/TorrentEngine.cpp` | 100% Portable | Uses `libtorrent-rasterbar` + `OpenSSL` |
| `src/storage/Database.cpp` | 100% Portable | Uses `sqlite3` (UTF-8 paths) |
| `src/core/NetworkInterface.cpp` | macOS/POSIX only | Replace `getifaddrs` / `IP_BOUND_IF` with Win32 `GetAdaptersAddresses()` (`iphlpapi.lib`) + `CURLOPT_INTERFACE` |
| `src/net/ExtensionBridge.cpp` | POSIX sockets | Add Winsock2 (`<winsock2.h>`, `WSAStartup`, `closesocket`) abstraction |
| `src/net/udm_native_host.cpp` | POSIX `fork`/`execl` | Add `#ifdef _WIN32` using `CreateProcessW` / `ShellExecuteW` + Windows Registry NativeMessagingHosts |
| `src/ui/*.mm` | macOS Cocoa/AppKit | Implement Windows UI in **Qt 6 (Widgets)** or **WinUI 3 / Win32** linking directly to `Orchestrator` |
| `extension/` (MV3) | 100% Portable | Works identically on Chrome, Edge, and Brave on Windows |

## 2. Zero-Error Build & CI Strategy
- **Build System:** `CMake` + `vcpkg` (`curl`, `sqlite3`, `libtorrent`, `openssl`) so macOS (`clang++`) and Windows (`MSVC` / `clang-cl`) share identical dependency versions.
- **CI Runner:** GitHub Actions (`windows-latest` + `macos-latest`) compiles `UDM.exe`, `udm_native_host.exe`, runs `test_suite` and `test_audit_suite`, and packages an Inno Setup / WiX installer (`UDM-Setup-x64.exe`).

## 3. Zero-Server Auto-Update Architecture
You do **not** need to pay for or host a backend server to auto-update UDM for all users:

1. **Free Hosting via GitHub Releases (Recommended):**
   - Publish each release tag (`v2.2.0`) on GitHub Releases with:
     - `UniversalDownloaderManager.dmg` (macOS)
     - `UDM-Setup-x64.exe` (Windows)
     - `checksums.sha256` (or `latest.json` containing `version`, `url`, `sha256`, `notes`)
2. **In-App Update Check (Using Existing `libcurl`):**
   - On startup (and every 24h), UDM fetches `https://api.github.com/repos/<owner>/<repo>/releases/latest` (or a static `version.json` on GitHub Pages).
   - Compares semantic version (`2.1.1` vs `latest.tag_name`).
3. **Verified Download & Handoff:**
   - Downloads the installer using UDM's own `DownloadTask` / `libcurl` pipeline.
   - Verifies the **SHA-256** hash with OpenSSL (`EVP_Digest`) before executing anything.
   - **Windows:** Launches `UDM-Setup-x64.exe /SILENT` and exits `UDM.exe` so locked binaries can be replaced cleanly.
   - **macOS:** Uses **Sparkle 2** or mounts the `.dmg` and replaces `/Applications/Universal Download Manager.app` on relaunch.
4. **Browser Extension Auto-Update:**
   - Chrome Web Store / Edge Add-ons auto-update the extension automatically for all users with zero server needed.
