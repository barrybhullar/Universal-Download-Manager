# Universal Download Manager (UDM)

**Universal Download Manager (UDM)** is a high-speed, native macOS multi-interface network bonding download manager and BitTorrent client built in Modern C++ (C++20) and Apple Cocoa/AppKit.

## Key Features

- **Multi-Interface Network Bonding:** Aggregates bandwidth across multiple physical network interfaces (`en0` Wi-Fi, `en7` Gigabit Ethernet, USB 4G/5G Tethering) via socket-level interface binding (`IP_BOUNDIF`).
- **High-Performance Multi-Segment Engine:** Dynamically splits HTTP/HTTPS file transfers into parallel segmented chunks with dynamic work-stealing.
- **Integrated BitTorrent Client:** Embedded `libtorrent-rasterbar` engine for peer swarm downloading with multi-adapter routing.
- **Native macOS Interface:** 100% native AppKit UI with traffic-light window controls, dark mode, real-time speed graphs, and standalone popout stream inspectors.
- **Local IPC Bridge:** RESTful JSON API running on `http://127.0.0.1:41785` for browser extensions and external integrations.
- **Browser Extension:** "UDM - Universal Download Manager" Chrome/Brave extension featuring network request sniffing, media stream detection (HLS/DASH/MP4), floating download widget, and magnet click capture.

## Build & Installation

### Requirements
- macOS 14.0+
- Xcode Command Line Tools (`clang++` with C++20 support)
- `libtorrent-rasterbar`, `openssl@3`, `sqlite3`, `curl`

### Building Native Application
```bash
# Build binary and bundle application
make clean
make all

# Package macOS Disk Image (DMG)
make dmg

# Install to /Applications
make install
```

## Architecture

- `src/core/`: Network interface enumeration (`NetworkInterface`), multi-threaded range downloader (`DownloadTask`), BitTorrent engine (`TorrentEngine`), and system orchestrator (`Orchestrator`).
- `src/ui/`: Native Cocoa interface (`MainWindow`, `PopoutDownloader`, `PreferencesWindow`, `DownloadConfirmationDialog`).
- `src/net/`: Local loopback HTTP REST bridge (`ExtensionBridge`).
- `src/storage/`: SQLite3 database persistence (`Database`).
- `extension/`: Chrome/Brave Manifest V3 browser extension.
