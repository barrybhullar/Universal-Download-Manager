# System Architecture Document
## Universal Download Manager (UDM)

### 1. High-Level Architecture
UDM consists of four interconnected architectural layers:
```
  [Browser Extension] ──────── (HTTP Port 41785) ────────┐
                                                         ▼
[Cocoa GUI: MainWindow / Popout / Confirmation] ◄──► [ExtensionBridge]
                          ▲                              ▲
                          │                              │
                          ▼                              ▼
                 [Orchestrator (C++20)] ────────► [Database (SQLite3)]
                   ├── [DownloadTask (libcurl / yt-dlp)]
                   ├── [NetworkInterface (Multi-WAN Bonding)]
                   └── [TorrentEngine (libtorrent)]
```

### 2. Components & Responsibilities
1. **`MainWindowController` (Objective-C++ / Cocoa)**:
   - Primary user interface: toolbar, category sidebar, downloads table, status bar.
   - Handles UI events: Open Folder, Open File, Properties, Add URL, Scheduler, Delete.
   - Listens to Orchestrator callbacks for new downloads, progress updates, and duplicate alerts.

2. **`DownloadConfirmationDialog`**:
   - Presents file name, category, directory, and estimated size before starting.
   - Detects on-disk collisions: prompts user for Overwrite / Auto-Rename / Cancel before committing.

3. **`PopoutDownloader`**:
   - Floating download progress window with real-time transfer rate, time remaining, and segment visualization.
   - Provides "Open File" and "Open Folder" buttons on completion.

4. **`Orchestrator` (Core Engine)**:
   - Manages task lifecycle (`tasks_`), pre-buffering, pausing, resuming, deduplication.
   - Detects active duplicate URLs and completed duplicate files; dispatches `DuplicateCallback` to GUI.

5. **`DownloadTask`**:
   - Direct HTTP/HTTPS chunk-bonded multi-connection engine using `libcurl` and socket interface binding.
   - Pinned worker-to-adapter topology: each worker thread is dedicated to a specific network interface (`en0` or `en7`), preventing socket teardown and keeping TCP keepalive connections warm.
   - Persistent shared file descriptor: file is opened once with `pwrite` concurrent writes, removing per-chunk open/close syscalls and NVMe write barriers.
   - Streaming engine for YouTube and media sites using `yt-dlp`:
     * Bypasses YouTube web SABR throttling via `--extractor-args "youtube:player_client=android,web"`.
     * Forces immediate reconnection if throttled via `--throttled-rate 100K`.
     * Utilizes parallel fragment downloads (`-N 16` or `aria2c`).
     * Supports browser cookie auto-detection to eliminate bot flags.

6. **`Database` (Storage)**:
   - Persists download records, segments, and application settings in SQLite3.
   - Batched atomic transactions (`BEGIN IMMEDIATE TRANSACTION` / `COMMIT`) for segment persistence.
   - Asynchronous debouncing: worker threads mark segments dirty; persistence is handled by the monitoring loop without blocking the download pipeline.
