# Architecture Document — Universal Download Manager (UDM)

## 1. System Overview
Universal Download Manager uses a decoupled 3-tier architecture:
1. **Engine Layer (Pure C++20):** Multi-threaded core coordinating socket binding, range downloading, token-bucket throttling, and SQLite persistence.
2. **Local IPC Layer (POSIX Sockets / HTTP):** Embedded REST server on `127.0.0.1:41785` interacting with browser extensions.
3. **Presentation Layer (Objective-C++ / AppKit):** Pure native macOS GUI utilizing `NSWindow`, `NSTableView`, `NSVisualEffectView` (Apple liquid vibrancy), and `NSProgressIndicator`.

```
+-----------------------------------------------------------+
|          Native macOS GUI (AppKit / Objective-C++)        |
|  - MainWindow (NSTableView, SearchField, ActionToolbar)   |
|  - PopoutDownloader (Segment Streams Grid, Peak Gauges)   |
+-----------------------------+-----------------------------+
                              | C++ Controller Bridge
+-----------------------------v-----------------------------+
|               Download Orchestrator (C++20)               |
|  - Task Queue & State Machine (std::mutex, std::jthread)  |
|  - 10-Second URL Deduplication Window                     |
+--------------+-----------------------------+--------------+
               |                             |
+--------------v--------------+ +------------v--------------+
|     Multi-Stream Worker     | |    SQLite3 Database       |
|  - HTTP/1.1 & 2 Range Chunk | |  - WAL Mode               |
|  - BSD Socket / IP_BOUNDIF  | |  - Resumption Recovery    |
|  - Token Bucket Throttler   | +---------------------------+
+--------------+--------------+
               |
+--------------v--------------+ +---------------------------+
|   Multi-NIC Bonding Core    | |    Browser Extension      |
|  - en7 (Gigabit Ethernet)   | |  - HTTP REST Bridge       |
|  - en0 (Wi-Fi 6)            | |  - Port 127.0.0.1:41785   |
+-----------------------------+ +---------------------------+
```

## 2. Multi-NIC Socket Binding on macOS
On macOS (Darwin), binding a raw TCP socket or HTTP connection to a specific physical interface is performed using:
- `setsockopt(sock_fd, IPPROTO_IP, IP_BOUNDIF, &if_index, sizeof(if_index))`
- Or `CURLOPT_INTERFACE` with the interface name (e.g. `"en7"` or `"en0"`).

## 3. Concurrency & Threading Model
- C++20 `std::jthread` and `std::stop_token` for automatic cooperative cancellation.
- Thread-safe queues protected by `std::mutex` and notified via `std::condition_variable`.
- Zero raw `new` / `delete`; strict `std::unique_ptr` and `std::shared_ptr` RAII resource management.
