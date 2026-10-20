# Universal Download Manager (UDM) Memory State

## Core Identity
- **Product Name:** Universal Download Manager (UDM)
- **Application Bundle:** `/Applications/Universal Download Manager.app`
- **Source Location:** `/Users/barrybhullar/Documents/Websites /Extensions/UDM`
- **Extension Location:** `/Users/barrybhullar/Documents/Websites /Extensions/UDM/extension`
- **HTTP Bridge:** `http://127.0.0.1:41785`

## Completed Milestones
1. **Clean Branding:** Completely eliminated any mention of "C++" across UI, headers, logs, and database paths.
2. **Conflict Cleanup:** Cleaned up duplicate processes and legacy artifacts.
3. **IDM Collapsible SplitView & Tree Sidebar:**
   - Replaced fixed sidebar with `NSSplitView` divider for flexible resizing and complete collapsing, eliminating empty gray space.
   - Dedicated `Categories` header bar with `✕` close/hide button and menu toggle.
   - Collapsible tree model with `[+]` / `[-]` toggle for `All Downloads` (children: `Compressed`, `Documents`, `Music`, `Programs`, `Video`), `Unfinished`, `Finished`, `Grabber projects`, `Queues`.
4. **Full IDM Toolbar:**
   - `Add URL`, `Resume`, `Stop`, `Stop All`, `Delete`, `Delete C...`, `Options`, `Scheduler`, `Start Qu...`, `Stop Qu...`, `Grabber`, plus Search downloads.
   - Fixed auto-layout to prevent label truncation.
5. **IDM Download Status Popout Window:**
   - 3 tabs: `Download status`, `Speed Limiter`, `Options on completion`.
   - Complete metadata: URL, Status (`Receiving data...`), File size, Downloaded, Transfer rate, Time left, Resume capability.
   - Green progress bar with percentage.
   - `Show details >>` / `<< Hide details` animated toggle (expands window height from 260px to 460px).
   - IDM Segmented Connection Bar with red vertical tick marks for stream start positions.
   - Connection streams table: `N.`, `Downloaded`, and `Info` (`Receiving data... (en0/en7)`).
6. **Browser Extension:**
   - Top-right outside-video floating button badge matching Screenshot 5.
   - Exact IDM dropdown menu with `Download all` and numbered quality options (`1. ... 1080p`, `2. ... 720p`, `3. ... 540p`, `4. ... 360p`, `5. ... MP3`).
   - Sky-blue selection highlight (`#8ec4f7`) with dark text.
7. **Industry-Standard Downloader Features & Robustness:**
   - **Audio Chime & Notifications:** Native chime (`NSSound "Glass"`) and macOS notification alerts when downloads complete.
   - **Context Menu:** "Restart / Redownload", "Copy Download URL", "Copy File Path", "Properties...", "Open", "Open Folder", "Delete".
   - **Double-Click Handling:** Intelligently opens completed files directly with default system handlers, or opens the IDM Download Status Popout for active/paused downloads.
   - **Site Grabber:** Asynchronous HTML crawler parsing video (`mp4`, `webm`, `m3u8`), audio (`mp3`, `flac`, `wav`), documents (`pdf`, `epub`), and archives (`zip`, `tar`, `dmg`) with batch queuing.
   - **Queue Scheduler:** Functional start/stop queue scheduler running as an automated background loop.
   - **Engine & Storage Safety:** Guarded NULL SQLite column reads, path traversal sanitization, graceful fallback from WAL to DELETE mode, and libcurl xferinfo cancellation.
8. **Verification & Delivery:**
   - Unit tests, regression tests, and protocol/E2E bonding tests passing 100% with exact SHA-256 integrity verification.
   - Built and codesigned with 0 errors into `/Applications/Universal Download Manager.app`.
