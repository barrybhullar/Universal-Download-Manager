# Universal Download Manager (UDM) — Master Architecture & Clone Blueprint

> **Complete Technical Specification, Engineering Blueprint, and System Architecture**
> *Created for future developers, maintainers, and system architects. Contains all specifications, protocols, algorithms, and build scripts required to understand, reproduce, or build an exact clone of Universal Download Manager (UDM).*

---

## 1. Executive Summary & System Overview

**Universal Download Manager (UDM)** is a high-performance native macOS desktop download acceleration software and browser extension ecosystem designed as a modern, line-speed replacement for legacy tools like *Internet Download Manager (IDM)* and *Free Download Manager (FDM)*.

### Core Capabilities
1. **Multi-WAN Network Bonding**: Aggregates throughput simultaneously across all active network adapters (e.g. `en0` Wi-Fi + `en7` Gigabit Ethernet / 5G hotspot) via direct interface-bound POSIX sockets.
2. **Sustained Line-Rate HTTP/2 & Range Acceleration**: Slices files into optimized chunks (e.g. 100 MB pieces), dedicating workers to pinned network interfaces to preserve warm TCP sockets, avoid TLS re-handshakes, and sustain 150+ MB/s transfers without speed drops.
3. **Comprehensive Browser Integration (Chrome/Edge/Brave MV3)**:
   - Transparent stream sniffer intercepting video, audio, HLS (`.m3u8`), and DASH (`.mpd`).
   - Seamless Chrome download handoff: cancels browser downloads in `chrome.downloads.onDeterminingFilename` to eliminate duplicate download prompts.
   - IDM-style floating video download panel on YouTube, streaming sites, and web pages.
4. **YouTube & Streaming Media Acceleration**:
   - Integrated `yt-dlp` acceleration engine utilizing Android player client API tokens (`youtube:player_client=android,web`) to bypass Google SABR throttling.
   - Multi-fragment concurrent streaming (`-N 16`) with automatic browser cookie synchronization.
5. **Native macOS AppKit User Interface**:
   - IDM-styled 2-pane toolbar and category sidebar, native dark/light mode support, and live progress bars.
   - Non-blocking asynchronous floating download popouts with connection visualization.
   - Contextual file operations ("Open Containing Folder", "Open File") and duplicate conflict resolution (Replace, Auto-Rename `(1)`, Cancel).
6. **Automatic Categorization & External Disk Sync**:
   - Files are automatically routed into `~/Downloads/UDM Downloads/<Category>` (`Video`, `Audio`, `Documents`, `Compressed`, `Programs`, `Torrents`, `General`).
   - Automatic pruning: downloads whose files are deleted externally from Finder or moved to Trash are auto-cleared from the download list.

---

## 2. Complete Architectural Hierarchy

```mermaid
graph TD
    subgraph Browser ["Web Browser (Chrome / Edge / Brave)"]
        CS["Content Script & DOM Sniffer"] -->|Message| BG["Background Service Worker (MV3)"]
        UI_EXT["Floating Download Panel / Popup"] -->|User Action| BG
        DL_API["chrome.downloads.onDeterminingFilename"] -->|Cancel Browser DL| BG
    end

    subgraph IPC ["Local REST API Bridge (127.0.0.1:41785)"]
        BG -->|POST /add-download| EB["ExtensionBridge (POSIX Sockets)"]
        BG -->|GET /health| EB
    end

    subgraph CoreEngine ["UDM Core Engine (C++20)"]
        EB -->|Dispatch| ORCH["Orchestrator"]
        ORCH -->|Lifecycle & Task Pool| DT["DownloadTask (HTTP/HTTPS)"]
        ORCH -->|P2P Engine| TE["TorrentEngine (libtorrent)"]
        ORCH -->|Hardware Probe| NI["NetworkInterface (getifaddrs)"]
    end

    subgraph MultiWAN ["Multi-WAN Bonding Layer"]
        DT -->|NIC Binding en0| SOK0["Socket Worker (Wi-Fi)"]
        DT -->|NIC Binding en7| SOK1["Socket Worker (Ethernet)"]
        SOK0 -->|Range Stream| APFS["Shared POSIX fd (pwrite)"]
        SOK1 -->|Range Stream| APFS
    end

    subgraph StorageLayer ["Persistence & State Layer"]
        ORCH -->|Transactions| DB["Database (SQLite3 WAL)"]
        DT -.->|Atomic Dirty Flag| DB
        DB -->|downloads, segments, settings| SQLITE[("udm.db")]
    end

    subgraph UI ["Native macOS GUI (Objective-C++ / AppKit)"]
        MW["MainWindowController"] -->|Poll / Action| ORCH
        POP["PopoutDownloader"] -->|Live Progress| DT
        CONF["DownloadConfirmationDialog"] -->|Pre-buffering| ORCH
        PREF["PreferencesWindow"] -->|Settings| ORCH
    end
```

---

## 3. Network Bonding & High-Speed Multi-Connection Engine

### 3.1 Network Interface Discovery & Adapter Pinning
Interface discovery uses POSIX `getifaddrs()` in [`src/core/NetworkInterface.cpp`](file:///Users/barrybhullar/Documents/Websites%20/Extensions/UDM/src/core/NetworkInterface.cpp).
Active, non-loopback IPv4 interfaces with valid gateway routes (e.g. `en0` and `en7`) are enumerated.

```cpp
// Pinned Worker Architecture
std::string worker_iface = adapters_[worker_id % adapters_.size()].name;
curl_easy_setopt(curl, CURLOPT_INTERFACE, worker_iface.c_str());
```

**Why Worker Pinning is Vital:**
If workers switch interfaces between sequential pieces, `CURLOPT_INTERFACE` forces `libcurl` to discard the socket, re-enter TCP 3-way handshake, re-negotiate TLS, and reset the TCP congestion window (`cwnd`) to slow-start. Pinning worker `w` to interface `worker_iface` for its entire lifetime preserves warm keep-alive sockets and HTTP/2 multiplexing across dozens of pieces.

### 3.2 Adaptive Piece Allocation & Shared POSIX File Descriptor
1. **Piece Sizing**:
   - Files $\ge$ 1 GB: **100 MB** pieces.
   - Files $\ge$ 128 MB: **64 MB** pieces.
   - Files $\ge$ 16 MB: **16 MB** pieces.
   - Smaller files: 1–4 MB pieces or single stream.
2. **Shared File Descriptor**:
   - Destination file is opened once before worker launch:
     ```cpp
     int shared_fd = open(dest_path.c_str(), O_CREAT | O_RDWR, 0644);
     ftruncate(shared_fd, total_size);
     ```
   - Parallel workers write concurrently using `pwrite(shared_fd, buffer, size, offset)`. `pwrite` is atomic with respect to the file pointer, eliminating open/close syscall latency and lock contention.
3. **Physical Disk Syncing**:
   - Per-chunk `fsync(fd)` is eliminated.
   - A single final `fcntl(shared_fd, F_FULLFSYNC)` is executed only when 100% of pieces are verified.

### 3.3 Libcurl High-Throughput Options
```cpp
curl_easy_setopt(curl, CURLOPT_BUFFERSIZE, 1048576L); // 1 MB socket buffer
curl_easy_setopt(curl, CURLOPT_TCP_NODELAY, 1L);     // Disable Nagle algorithm
curl_easy_setopt(curl, CURLOPT_TCP_KEEPALIVE, 1L);   // Persistent Keep-Alive
curl_easy_setopt(curl, CURLOPT_TCP_KEEPIDLE, 30L);
curl_easy_setopt(curl, CURLOPT_TCP_KEEPINTVL, 15L);
curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_2_0);
curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 30720L); // 30 KB/s watchdog
curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 4L);       // 4s timeout
```

### 3.4 Rolling-Window Speed Stabilization
Rather than computing instantaneous speed over 500 ms (which causes artificial drops when OS buffers flush), UDM maintains a 2.0-second rolling sample window with Exponential Moving Average:
$$\text{Speed}_{\text{window}} = \frac{\Delta \text{Bytes}}{\Delta t}$$
$$\text{Speed}_{\text{smoothed}} = \alpha \cdot \text{Speed}_{\text{window}} + (1 - \alpha) \cdot \text{Speed}_{\text{smoothed}} \quad (\alpha = 0.35)$$

---

## 4. Browser Extension & Chrome Integration Protocol

### 4.1 Native Browser Download Interception (`onDeterminingFilename`)
In Manifest V3 extensions, `chrome.downloads.onCreated` is asynchronous and may run after the browser displays the "Save As" file picker. UDM registers `chrome.downloads.onDeterminingFilename`:

```javascript
chrome.downloads.onDeterminingFilename.addListener(async (downloadItem, suggest) => {
    if (shouldCaptureDownload(downloadItem, autoCapture, captureFileTypes)) {
        cancelledDownloadIds.add(downloadItem.id);
        chrome.downloads.cancel(downloadItem.id, () => {
            chrome.downloads.erase({ id: downloadItem.id });
        });
        await sendDownloadToApp(downloadItem.finalUrl || downloadItem.url, downloadItem.filename, downloadItem.fileSize);
        return false; // Cancels native browser download prompt!
    }
    suggest();
});
```

### 4.2 Local REST API Specification
The UDM Desktop application runs a high-performance embedded HTTP server on `127.0.0.1:41785`.

| Endpoint | Method | Payload | Description |
| :--- | :---: | :--- | :--- |
| `/health` | `GET` | — | Returns `{"status":"ok","version":"2.0.0"}` |
| `/add-download` | `POST` | `{"url":"...","filename":"...","pageUrl":"...","sizeBytes":0}` | Enqueues and initiates accelerated download |
| `/add-torrent` | `POST` | `{"magnet":"magnet:?xt=..."}` | Loads torrent/magnet into TorrentEngine |
| `/downloads` | `GET` | — | Returns JSON array of all active and completed records |
| `/pause` | `POST` | `{"id":"<uuid>"}` | Pauses target download task |
| `/resume` | `POST` | `{"id":"<uuid>"}` | Resumes target download task |
| `/delete` | `POST` | `{"id":"<uuid>","delete_file":false}` | Deletes record (and optionally file on disk) |

---

## 5. Storage Schema & Categorization Pipeline

### 5.1 Database Schema (`SQLite3`)
Stored at: `~/Library/Application Support/UDM/udm.db`

```sql
CREATE TABLE IF NOT EXISTS downloads (
    id TEXT PRIMARY KEY,
    filename TEXT NOT NULL,
    source_url TEXT NOT NULL,
    destination_dir TEXT NOT NULL,
    total_size INTEGER DEFAULT 0,
    downloaded_size INTEGER DEFAULT 0,
    status TEXT NOT NULL,          -- 'downloading', 'paused', 'completed', 'error'
    progress REAL DEFAULT 0.0,
    speed_bps INTEGER DEFAULT 0,
    created_at TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS download_segments (
    download_id TEXT NOT NULL,
    segment_id INTEGER NOT NULL,
    start_byte INTEGER NOT NULL,
    end_byte INTEGER NOT NULL,
    downloaded_bytes INTEGER NOT NULL,
    bound_interface TEXT,
    status TEXT NOT NULL,          -- 'waiting', 'downloading', 'done', 'paused'
    PRIMARY KEY (download_id, segment_id)
);

CREATE TABLE IF NOT EXISTS settings (
    key TEXT PRIMARY KEY,
    value TEXT NOT NULL
);
```

### 5.2 Atomic Transaction Batching
To eliminate autocommit disk latency during piece completions:
```cpp
sqlite3_exec(db_, "BEGIN IMMEDIATE TRANSACTION;", nullptr, nullptr, nullptr);
// Bind and step through all segments in memory
sqlite3_exec(db_, "COMMIT TRANSACTION;", nullptr, nullptr, nullptr);
```

### 5.3 Categorized Folder Routing
All downloads default to `~/Downloads/UDM Downloads/<Category>`:
- **Video**: `.mp4`, `.mkv`, `.mov`, `.avi`, `.webm`, `.flv`, `.m4v`
- **Audio**: `.mp3`, `.flac`, `.wav`, `.aac`, `.m4a`, `.ogg`, `.opus`
- **Compressed**: `.zip`, `.rar`, `.7z`, `.tar`, `.gz`, `.bz2`, `.iso`
- **Documents**: `.pdf`, `.docx`, `.doc`, `.xlsx`, `.pptx`, `.txt`, `.csv`
- **Programs**: `.dmg`, `.pkg`, `.app`, `.exe`, `.msi`, `.apk`, `.deb`
- **Torrents**: `.torrent`, `magnet:?`
- **General**: All other MIME types

### 5.4 Automatic Pruning of Deleted Files
In the GUI polling loop (`refreshDownloads`), completed files are checked against `std::filesystem::exists(full_path)`. If a user moves a file to Trash or deletes it in Finder, UDM automatically calls `_orchestrator->delete_download(id, false)`, removing the ghost entry from the list.

---

## 6. Native AppKit User Interface Hierarchy

1. **`MainWindow.mm`**:
   - Master 2-pane Cocoa interface with IDM-style square toolbar.
   - All toolbar buttons and table view cells feature full macOS native hover tooltips (`toolTip`) displaying complete file names, full destination directories, exact byte sizes, URLs, and descriptions.
   - Sidebar with collapsible category tree and real-time badge counts.
2. **`PopoutDownloader.mm`**:
   - Floating IDM-style single download dialog.
   - Expandable details tray (`Show details >>`) visualizing multi-connection piece allocations in real-time.
   - Native "Open File" and "Open Folder" action buttons upon completion.
3. **`DownloadConfirmationDialog.mm`**:
   - Displays file details, estimated size, category selector, and destination directory.
   - On-disk duplicate collision detection offering: Overwrite, Auto-Rename `(1)`, or Cancel.

---

## 7. How to Clone and Build UDM from Scratch

### 7.1 System Requirements & Prerequisites
- macOS 12.0 (Monterey) or later (Apple Silicon M1/M2/M3/M4 or Intel x86_64).
- Xcode Command Line Tools (`xcode-select --install`).
- Homebrew packages:
  ```bash
  brew install curl sqlite3 libtorrent-rasterbar openssl@3 yt-dlp ffmpeg
  ```

### 7.2 Directory Structure
```text
UDM/
├── Makefile
├── PRD.md
├── ARCHITECTURE.md
├── DECISIONS.md
├── TASKS.md
├── MEMORY.md
├── UDM_MASTER_ARCHITECTURE_AND_CLONE_GUIDE.md
├── src/
│   ├── main.mm
│   ├── core/
│   │   ├── DownloadTask.hpp / .cpp
│   │   ├── Orchestrator.hpp / .cpp
│   │   ├── TorrentEngine.hpp / .cpp
│   │   └── NetworkInterface.hpp / .cpp
│   ├── net/
│   │   └── ExtensionBridge.hpp / .cpp
│   ├── storage/
│   │   └── Database.hpp / .cpp
│   └── ui/
│       ├── MainWindow.h / .mm
│       ├── PopoutDownloader.h / .mm
│       ├── DownloadConfirmationDialog.h / .mm
│       └── PreferencesWindow.h / .mm
├── extension/
│   ├── manifest.json
│   ├── background.js
│   ├── content.js
│   ├── popup.html / .js
│   └── icons/
└── tests/
    ├── test_suite.cpp
    └── test_audit_suite.cpp
```

### 7.3 Build & Packaging Commands
```bash
# 1. Compile all source files and run automated unit & audit tests
make test

# 2. Build production binary, package .app bundle, and codesign
make all

# 3. Generate standalone distribution DMG installer
make dmg

# 4. Install and replace system application
make install
```

---

## 8. Permanent Architectural Invariants (Do Not Break)
1. **Never Re-introduce Blocking `fsync` Inside Network Threads**: `fsync(fd)` blocks the kernel vnode for all threads on APFS. Always use `pwrite()` and sync only at 100% completion.
2. **Never Truncate Active Worker Byte Ranges Mid-Flight**: Truncating active segments triggers `CURLE_WRITE_ERROR`, kills TCP connections, and destroys line-rate performance.
3. **Always Wrap SQLite Batch Writes in Transactions**: Unbatched queries issue individual disk write barriers that stall CPU cores.
4. **Always Intercept Browser Downloads in `onDeterminingFilename`**: Never rely solely on `onCreated` if Chrome download popups must be prevented.
