# Universal Download Manager (UDM)

**Universal Download Manager (UDM)** is a high-performance, native macOS download accelerator, media extractor, and BitTorrent client built with modern **C++20** and native **Cocoa / AppKit**. It combines multi-interface network bonding, chunked parallel HTTP/HTTPS downloads, seamless browser media sniffing, lossy/lossless audio extraction, and BitTorrent engine integration into a unified macOS application.

---

## Table of Contents
1. [Overview & Purpose](#overview--purpose)
2. [Key Features](#key-features)
3. [Architecture & Tech Stack](#architecture--tech-stack)
4. [How UDM Works Under the Hood](#how-udm-works-under-the-hood)
   - [1. Browser Extension & Stream Sniffing](#1-browser-extension--stream-sniffing)
   - [2. Local IPC Communication Bridge](#2-local-ipc-communication-bridge)
   - [3. Download Orchestration & Task Routing](#3-download-orchestration--task-routing)
   - [4. Multi-Interface Bonding & Segmented Transfer](#4-multi-interface-bonding--segmented-transfer)
   - [5. BitTorrent Engine](#5-bittorrent-engine)
   - [6. Media Extraction & YouTube Integration](#6-media-extraction--youtube-integration)
   - [7. SQLite Persistence & Queue Management](#7-sqlite-persistence--queue-management)
5. [Project Structure](#project-structure)
6. [How to Build, Install & Package](#how-to-build-install--package)
7. [How to Use the App & Extension](#how-to-use-the-app--extension)

---

## Overview & Purpose

Traditional download managers for macOS often lack deep system integration, true multi-network bonding, or modern web-video capture capabilities. UDM was engineered to bridge this gap by offering:
- **IDM-style video sniffer bar** embedded directly on web video players.
- **Hardware network bonding** that binds download threads across multiple physical network interfaces simultaneously (e.g., Ethernet + Wi-Fi) for maximum throughput.
- **Native macOS desktop experience** with smooth Dark Mode, Apple Silicon / ARM64 optimization, responsive progress popouts, and clean category filtering.

---

## Key Features

### 1. Multi-Interface Network Bonding
- Automatically detects all active network adapters (Ethernet `en7`, Wi-Fi `en0`, USB dongles, etc.).
- Binds parallel download segments to specific network hardware interfaces via `CURLOPT_INTERFACE`.
- Aggregates bandwidth across multiple internet connections to achieve speeds beyond a single interface limit.

### 2. Multi-Segment Chunked HTTP/HTTPS Engine
- Splits large files into up to 8 parallel range-request segments.
- Dynamic resume support for paused or interrupted connections.
- In-memory thread-safe write offsets directly mapped to disk with byte-level integrity.

### 3. Smart Browser Extension & Media Sniffer
- Manifest V3 Chrome / Brave / Edge extension.
- Embedded sniffer hooks into `fetch`, `XMLHttpRequest`, HTML5 `<video>`, and MediaSource Extensions (MSE).
- Injects an IDM-style floating download pill directly over videos on YouTube, Vimeo, streaming platforms, and embedded iframes.
- Dropdown menu allows 1-click selection of video resolutions (1080p, 720p, 480p, 360p) and audio formats (Lossless WAV, 320kbps MP3, original M4A).

### 4. YouTube & Streaming Video Resolution
- Handles ephemeral session-locked `.googlevideo.com` streams by extracting and routing canonical watch URLs.
- Integrated with `yt-dlp` and `ffmpeg` backend for reliable muxing of DASH video + audio tracks.

### 5. Native BitTorrent Engine
- Integrated `libtorrent-rasterbar` v2 engine with full C++20 standard compliance.
- Supports `.torrent` files and `magnet:` URI links.
- Distributed Hash Table (DHT), PeX (Peer Exchange), Local Peer Discovery (LSD), and encrypted peer connections.

### 6. Native macOS Desktop UI
- Built in Objective-C++ (`Cocoa` / `AppKit`).
- Sidebar category filters: All, Downloading, Completed, Video, Audio, Documents, Compressed, Torrents.
- Popout mini-downloader and task confirmation dialogs.
- Persistent SQLite3 database recording downloads, segment chunks, timestamps, speeds, and error states.

---
## Architecture & Tech Stack

| Layer | Technology | Role |
|---|---|---|
| **UI / Desktop** | Objective-C++ (`.mm`), Cocoa, AppKit | Native macOS windows, custom toolbar, sidebar navigation, dialogs |
| **Core Engine** | C++20, POSIX threads, atomics | Orchestrator, DownloadTask, multi-segment scheduling |
| **Networking** | `libcurl`, `sys/socket.h`, `ifaddrs.h` | Range requests, socket binding, multi-interface aggregation |
| **Torrents** | `libtorrent-rasterbar` (2.x), OpenSSL | BitTorrent sessions, magnet resolution, peer seeding/leeching |
| **Media Extraction** | `yt-dlp`, `ffmpeg` | DASH video/audio downloading, transcoding to lossless WAV / MP3 |
| **Storage** | `SQLite3` | Persistent download records, segments state, user preferences |
| **Browser Extension** | JavaScript (ES6+), Manifest V3 | DOM sniffing, WebRequest listeners, floating player UI |
| **IPC Bridge** | Embedded HTTP JSON-RPC (`127.0.0.1:41785`) | Secure local loopback communication between extension and desktop app |

---

## How UDM Works Under the Hood

```mermaid
flowchart TD
    A[Web Page / Video Player] -->|Sniffer / DOM| B[UDM Browser Extension]
    B -->|HTTP POST 127.0.0.1:41785| C[ExtensionBridge Server]
    C -->|Parse JSON-RPC| D[Orchestrator]
    D -->|Check URL Type| E{Torrent or HTTP/Video?}
    E -->|Magnet / Torrent| F[TorrentEngine (libtorrent)]
    E -->|YouTube / Media| G[DownloadTask: yt-dlp + ffmpeg]
    E -->|Standard HTTP/S| H[DownloadTask: Segmented curl]
    H -->|Interface Bonding| I[en0 Wi-Fi + en7 Ethernet]
    D <--> J[(udm.db SQLite)]
    D --> K[Native Cocoa UI (MainWindow)]
```

### 1. Browser Extension & Stream Sniffing
- The extension uses `document_sniffer.js` injected at `document_start` across all frames (`all_frames: true`).
- It intercepts network requests (`webRequest.onHeadersReceived`) and player source assignments, identifying `.m3u8`, `.mpd`, `.mp4`, `.webm`, and DASH streams.
- An interactive floating button is overlaid on top of detected `<video>` elements, displaying available quality presets.

### 2. Local IPC Communication Bridge
- The native app runs a lightweight HTTP server (`ExtensionBridge.cpp`) bound strictly to loopback `127.0.0.1:41785`.
- Endpoints supported:
  - `GET /health` & `GET /info`: Returns app status (`Universal Download Manager`), version, and active state.
  - `POST /add-download`: Accepts URL, suggested filename, referrer, and page URL.
  - `POST /add-torrent`: Accepts magnet URI or torrent link.

### 3. Download Orchestration & Task Routing
- When a download request arrives, `Orchestrator` generates a unique task ID and determines the download strategy:
  - If it is a `magnet:` link or ends with `.torrent`, it routes to `TorrentEngine`.
  - If it is a YouTube video (`youtube.com`, `youtu.be`, or redirected `googlevideo.com`), it routes to `run_ytdlp()`.
  - If it is a direct file or chunked media, it launches multi-segment range requests.

### 4. Multi-Interface Bonding & Segmented Transfer
- `NetworkInterface::get_active_interfaces()` scans system interfaces (`en0`, `en7`, etc.) via `getifaddrs`.
- `DownloadTask` queries the server for `Accept-Ranges` and `Content-Length`.
- The total file size is divided into up to 8 equal byte ranges ($start_i$ to $end_i$).
- Each segment worker thread binds to an available network adapter in a round-robin cycle, maximizing total physical pipe capacity.

### 5. BitTorrent Engine
- Managed by `TorrentEngine.cpp`, wrapping `libtorrent::session`.
- Downloads metadata directly from the BitTorrent DHT swarm for magnet links.
- Automatically notifies the Orchestrator on state changes (checking, downloading, seeding, finished).

### 6. Media Extraction & YouTube Integration
- When downloading from video platforms, `DownloadTask` invokes `/opt/homebrew/bin/yt-dlp` using non-blocking POSIX pipes.
- Real-time progress is scraped using `--progress-template` and fed into the desktop UI.
- When lossless audio or MP3 is selected, `yt-dlp` extracts and converts the audio streams via `ffmpeg`.

### 7. SQLite Persistence & Queue Management
- Database location: `~/Library/Application Support/UDM/udm.db`.
- Records download status (`downloading`, `paused`, `completed`, `error`), downloaded bytes, total bytes, speed, and per-segment ranges.

---

## Project Structure

```text
UDM/
├── assets/                     # Application icons and branding assets
│   ├── AppIcon.icns            # Compiled macOS squircle icon
│   └── UDM.iconset/            # Multi-resolution icon set (16x16 to 512x512@2x)
├── docs/                       # Architecture, PRD, and design docs
├── extension/                  # Chrome / Brave / Edge Browser Extension (MV3)
│   ├── manifest.json           # Extension metadata and permissions
│   ├── background.js           # Background service worker & stream listener
│   ├── content.js              # Floating IDM-style player UI
│   ├── document_sniffer.js     # Low-level network & MSE stream hook
│   ├── popup.html / popup.js   # Extension popup interface
│   └── icons/                  # Extension toolbar icons
├── src/
│   ├── core/                   # Download & networking engines
│   │   ├── DownloadTask.cpp/.hpp    # Multi-segment HTTP & yt-dlp execution
│   │   ├── NetworkInterface.cpp/.hpp# Adapter discovery and bonding
│   │   ├── Orchestrator.cpp/.hpp    # Task lifecycle & category management
│   │   └── TorrentEngine.cpp/.hpp   # libtorrent BitTorrent integration
│   ├── net/
│   │   └── ExtensionBridge.cpp/.hpp # IPC bridge for browser extension
│   ├── storage/
│   │   └── Database.cpp/.hpp        # SQLite persistence layer
│   ├── ui/                     # Native macOS Cocoa / AppKit UI
│   │   ├── MainWindow.mm/.hpp       # Main window, sidebar, and table view
│   │   ├── PopoutDownloader.mm/.hpp # Progress popout window
│   │   └── PreferencesWindow.mm     # Settings and adapter selection
│   └── main.mm                 # macOS Application entry point
├── tests/                      # Unit tests & E2E bonding verification
├── Makefile                    # Build system & DMG packager
├── README.md                   # Quick start summary
└── UDM.md                      # Complete system documentation (This file)
```

---

## How to Build, Install & Package

### Prerequisites
Install required dependencies via Homebrew:
```bash
brew install libtorrent-rasterbar curl openssl@3 ffmpeg yt-dlp
```

### Build Commands

1. **Compile the binary and assemble the App Bundle:**
   ```bash
   make -j4
   ```

2. **Install directly into `/Applications`:**
   ```bash
   make install
   ```
   *(Installs to `/Applications/Universal Download Manager.app`)*

3. **Create the DMG installer disk image:**
   ```bash
   make dmg
   ```
   *(Outputs `build/UniversalDownloaderManager.dmg`)*

4. **Clean the build artifacts:**
   ```bash
   make clean
   ```

---

## How to Use the App & Extension

### 1. Launching UDM
- Open `/Applications/Universal Download Manager.app` or run `./build/UDM` from terminal.
- The app launches the main dashboard and starts the local IPC bridge on `127.0.0.1:41785`.

### 2. Loading the Browser Extension
1. Open Google Chrome, Brave, or Microsoft Edge.
2. Navigate to `chrome://extensions`.
3. Enable **Developer mode** (top-right toggle).
4. Click **Load unpacked** and select the `extension/` folder inside this repository.
5. Pin the UDM icon to your toolbar.

### 3. Downloading Videos & Audio
- Visit any video on YouTube or other streaming sites.
- A **UDM Download** button appears over the video player.
- Click to open the quality menu and choose your desired video resolution (1080p, 720p, etc.) or lossless audio (WAV / 320k MP3).
- UDM automatically manages the download in the desktop app with live progress tracking.

### 4. Downloading Torrents
- Click on any `magnet:` link in your browser or paste the magnet link / file path into UDM.
- The torrent task immediately joins the DHT swarm and begins multi-peer downloading.
