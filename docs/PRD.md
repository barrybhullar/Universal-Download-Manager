# Product Requirements Document (PRD) — Universal Download Manager (UDM)

## 1. Executive Summary
**Universal Download Manager (UDM)** is an ultra-high-speed, native macOS network-aggregating download manager rebuilt entirely in **Modern C++ (C++20)** and **Apple AppKit/Cocoa**. It binds multiple physical network interfaces (`en7` Gigabit Ethernet + `en0` Wi-Fi) simultaneously, dynamically segments HTTP/HTTPS files into parallel multi-threaded chunks, and interfaces with Brave/Chrome browser extensions via an embedded HTTP REST bridge on port `41785`.

### Problem Statement
Standard downloaders (and browser built-in downloads) use a single TCP connection over a single network card. Universal Download Manager utilizes socket-level binding (`IP_BOUNDIF` / `SO_BINDTODEVICE`) to saturate all available network adapters in parallel while consuming less than 20MB of RAM with zero webview overhead.

## 3. Target User & Platform
* **Platform:** macOS 14.0+ (Apple Silicon arm64)
* **Users:** Power users, media collectors, network enthusiasts downloading large videos, OS images, game assets, and archives.

## 4. MVP Functional Scope
1. **Network Bonding Engine:** Auto-discover active physical network interfaces and bind download streams across Ethernet and Wi-Fi.
2. **Multi-Stream Range Downloader:** Download files in 4 to 32 concurrent HTTP range chunks with dynamic work stealing.
3. **IDM-Grade Native UI:** 100% native macOS window with traffic-light integrated header, sortable `NSTableView` with status badges, and standalone popout downloader.
4. **Browser Companion Bridge:** High-speed embedded HTTP server listening on `127.0.0.1:41785` receiving auto-sniffed media streams from the extension.
5. **Deduplication:** Prevent duplicate downloads for identical URLs within a 10-second window.
6. **Persistence:** SQLite3 storage in WAL mode for crash recovery and download resumption.

## 5. Explicit Out-of-Scope (Non-MVP)
* Cloud syncing between machines.
* Commercial payment paywalls / DRM bypass.
