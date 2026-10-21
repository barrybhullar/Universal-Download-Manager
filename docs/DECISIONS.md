# Architecture Decision Records (ADRs) — Universal Download Manager (UDM)

## ADR-001: Modern C++20 Standard
* **Context:** The previous Tauri/Rust implementation required a Webview runtime (WebKit) which increased RAM consumption to ~80-100MB and could feel web-like.
* **Decision:** Rebuild the application in Modern C++20 with native macOS AppKit.
* **Consequences:** Native OS memory usage (~15MB), zero webview runtime dependencies, instant sub-second startup time.

## ADR-002: Native macOS AppKit (Objective-C++) for Presentation
* **Context:** We evaluated Qt6 vs pure AppKit via Objective-C++.
* **Decision:** Use Objective-C++ (`.mm`) to interface C++20 engine classes directly with Apple's native AppKit (`NSWindow`, `NSTableView`, `NSVisualEffectView`).
* **Consequences:** Compiles directly with Apple Clang with zero external gigabyte-sized SDK downloads (Qt6), producing a compact ~5MB binary.

## ADR-003: Interface-Level Socket Binding via IP_BOUNDIF
* **Context:** Multi-NIC aggregation requires distributing parallel HTTP streams across Ethernet (`en7`) and Wi-Fi (`en0`).
* **Decision:** Use macOS BSD socket option `IP_BOUNDIF` and `CURLOPT_INTERFACE` to explicitly bind sockets to network interfaces by name/index.

## ADR-004: Native Audio & Notification Feedback for Completion Events
* **Context:** Industry standard download managers (IDM, Free Download Manager) deliver auditory and visual confirmation upon download completion.
* **Decision:** Use macOS native `NSSound` (`@"Glass"`) and `NSUserNotificationCenter` for high-performance, non-blocking completion alerts.

## ADR-005: SQLite Fallback and NULL-Safe Column Access
* **Context:** High-concurrency or sandboxed environments can experience transient locking or missing text fields causing NULL pointer dereferences in `sqlite3_column_text`.
* **Decision:** Implement `safe_text()` wrapper returning empty string for NULL columns, and fallback gracefully from WAL journal mode to DELETE journal mode if shared-memory lock fails with disk I/O error.

## ADR-006: Dynamic Piece Queue Worker Pool & Anti-Throttling Architecture
* **Context:** Static chunk partitioning causes CDN connection rate-limiting/throttling down to 600KB/s on multi-gigabyte transfers and thread dropout toward completion.
* **Decision:** Implement an adaptive piece queue (100MB for 2GB+ files, 64MB default) with a persistent worker pool of 8–16 connections. Each completed piece calls `fsync()` to physically commit to disk and is recorded in SQLite as `done`. Workers pull subsequent pieces continuously over fresh TCP connections to preserve maximum burst throughput. Speed is smoothed using an Exponential Moving Average ($\alpha=0.22$).

## ADR-007: Reverse-Engineered IDM Dynamic In-Half Splitting & Persistent Sockets
* **Context:** IDM achieves 10x higher throughput than naive multi-connection downloaders by eliminating TCP/TLS handshakes, scaling socket buffers, and actively stealing work.
* **Decision:** Keep `CURL*` connection handles alive across segment downloads via HTTP Keep-Alive; tune socket buffers to 512KB (`CURLOPT_BUFFERSIZE`); disable Nagle's algorithm (`TCP_NODELAY`); aggregate writes into 256KB RAM chunks before invoking POSIX `pwrite`; and implement IDM's proprietary "In-Half" rule where idle connections dynamically split the largest remaining active segment in half in real-time.

## ADR-008: Universal Streaming Engine & Custom Domain Management
* **Context:** The user reported issues with YouTube and other streaming sites/apps, requesting dual-mode extraction, support for arbitrary streaming platforms, and a UI settings panel to add/manage custom sites.
* **Decision:** 
  1. Expand streaming detection beyond hardcoded YouTube domains to an extensible database-persisted domain list covering 15+ major platforms (YouTube, Vimeo, Twitch, TikTok, Dailymotion, Facebook, Instagram, Twitter/X, SoundCloud, Bilibili, Rumble, Kick, Reddit, Streamable).
  2. Implement dual extraction modes in `AppSettings`: `Automatic (yt-dlp + ffmpeg multi-stream)` and `Direct Stream (libcurl multi-segmented)`.
  3. Support configurable quality levels (`best`, `1080p`, `720p`, `480p`, `audio_only`).
  4. Inject macOS Homebrew environment paths (`/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin`) in child process runner to eliminate binary execution failures when launched from macOS Finder.
  5. Provide a dedicated "Streaming & Sites" Preferences tab with binary path auto-detection badges and interactive domain manager.
  6. Automatically preserve clean page URLs across the browser extension and native bridge for all streaming sites.

## ADR-009: Endgame Mode, Anti-Stall Socket Watchdog & Verified Progress
* **Context:** Downloads slowed down to ~20 KB/s near the tail end, progress falsely displayed 100% while transfers were incomplete, and downloads eventually timed out or failed.
* **Decision:**
  1. **Verified Progress Calculation:** Compute `downloaded_size` and `progress` strictly from the sum of verified segment bytes on disk. Progress reaches 100% ONLY when all segments are confirmed `done`, capping false completion displays at 99.9% while remaining bytes download.
  2. **Endgame Adaptive Split Threshold:** Lower the dynamic work-stealing split threshold from 4MB down to 128KB when total remaining bytes < 16MB, keeping all worker threads actively assisting on the remaining slices instead of idling.
  3. **Anti-Stall Watchdog (`CURLOPT_LOW_SPEED_LIMIT` = 30 KB/s, `CURLOPT_LOW_SPEED_TIME` = 4s):** Automatically aborts connections that freeze or get throttled by CDN edge nodes, immediately re-requesting the un-downloaded portion over a fresh connection.
  4. **Clean Socket Lifecycle:** Tainted connections (e.g. from premature chunk truncation or write errors) are cleanly reset with `curl_easy_cleanup` instead of dirty socket reuse, preventing `CURLE_PARTIAL_FILE` (error 18) and `CURLE_RECV_ERROR` (error 56).
  5. **Streaming Muxing / Finalizing State:** Transition status to "Finalizing media..." when yt-dlp finishes network download and ffmpeg executes muxing, avoiding speed decay panic and premature error triggers.
