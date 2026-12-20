# Product Requirements Document (PRD)
## Universal Download Manager (UDM) — YouTube Speed, Duplicates & Folder Navigation

### 1. Overview & Problem Statement
Users reported three core issues impacting daily use:
1. **Slow YouTube & Streaming Downloads**: Speeds drop or throttle to ~50–100 KB/s on YouTube and media streams due to aggressive SABR rate-limiting on web player clients and the inclusion of `--no-cookies` which flags requests as anonymous bots.
2. **Duplicate Downloads Without Confirmation**: Attempting to download the same URL or file twice starts a redundant second download in parallel or silently overwrites the file without asking the user to Replace, Auto-Rename, or Cancel.
3. **"Open Containing Folder" and "Open File" Not Working**: Context menu actions `onOpenFileContext` and `onOpenFolderContext` were defined in the table menu but had no implementation in `MainWindowController`. `PopoutDownloader` also lacked an "Open Folder" button.

### 2. Objectives & User Stories
- **US-1 (Fast YouTube & Streaming)**: As a user, I want YouTube downloads to run at full bandwidth (10–100+ MB/s) by bypassing YouTube's web SABR throttling and utilizing multi-connection fragment downloads.
- **US-2 (Duplicate Conflict Resolution)**: As a user, when I add an existing download or target an existing file, UDM must warn me and provide options to: (1) Replace/Download Again, (2) Auto-Rename (e.g., `file (1).mp4`), (3) Reveal existing file in Finder, or (4) Cancel.
- **US-3 (Instant Folder & File Access)**: As a user, clicking "Open Containing Folder" (via context menu, toolbar, or popout dialog) must immediately reveal the file highlighted in Finder. Clicking "Open File" must launch the file in its default system viewer.
- **US-4 (Sustained High-Speed HTTP Downloads & No Mid-Stream Drop)**: As a user, downloads starting at line speed (~150 MB/s) must sustain high speed without crashing or dropping to 20–30 MB/s at ~25% or stalling at 98–100%. TCP connections must stay warm across sequential pieces without interface thrashing or mid-stream socket aborts.
- **US-5 (Browser Download Cancellation & Sync)**: When a download is captured by UDM, the browser extension must cancel the native browser download and prevent Chrome/Edge from simultaneously prompting the native "Save As" dialog or downloading the file twice.
- **US-6 (Auto-Remove Deleted Files)**: If a downloaded file is deleted from its disk path (e.g. moved to Trash or deleted in Finder), UDM must detect this and automatically remove the completed download record from the software table.
- **US-7 (Hover Tooltips for Full Feature Titles)**: When hovering over toolbar buttons (especially truncated buttons like "Delete C...", "Start Qu...", "Stop Qu...") or table cells with long filenames/paths/URLs, native macOS tooltips must pop up showing the full feature name and detailed explanation.
- **US-8 (Categorized Storage in UDM Downloads)**: Downloaded files must default into `~/Downloads/UDM Downloads/<Category>` (e.g., `Video`, `Audio`, `Documents`, `Compressed`, `Programs`, `Torrents`), automatically chosen by UDM based on file type.
- **US-9 (Master Architecture & Clone Blueprint)**: Create a standalone master Markdown document (`UDM_MASTER_ARCHITECTURE_AND_CLONE_GUIDE.md`) explaining the full system architecture, network bonding, extension bridge, database, and UI so anyone can clone or understand the app in the future.

### 3. Out of Scope
- Modifying download speed-related code in `DownloadTask.cpp` (speed is verified perfect; must preserve all network optimizations).
- Rewriting the entire application from C++/Objective-C into Swift.
- Bypassing DRM-protected content (e.g. Widevine L1).

### 4. Acceptance Criteria
- [x] Context menu "Open Containing Folder" and "Open File" work reliably for completed and in-progress files.
- [x] Toolbar features an "Open Folder" button that reveals selected file or the downloads directory.
- [x] `PopoutDownloader` includes an "Open Folder" button alongside "Open File" upon completion.
- [x] Duplicate active download triggers a "Download already active" alert and brings existing progress popout to front.
- [x] Duplicate completed download presents choice: Replace, Auto-Rename, Open File, or Cancel.
- [x] Existing on-disk file conflict in `DownloadConfirmationDialog` prompts user to Replace, Auto-Rename, or Cancel.
- [x] YouTube streaming engine uses `--extractor-args "youtube:player_client=android,web"`, `--throttled-rate 100K`, `-N 16`, and eliminates `--no-cookies`.
- [x] Sustained high-speed downloads: workers stay pinned to dedicated network adapters to prevent socket teardown.
- [x] No mid-stream segment splitting thrash or premature curl handle recycling.
- [x] Batched SQLite persistence inside transactions; non-blocking worker threads.
- [x] Browser extension cancels native browser downloads via `onDeterminingFilename` to eliminate duplicate download prompts.
- [x] Auto-remove missing files: files deleted from disk are automatically cleared from the UDM download list.
- [x] Full feature title tooltips appear on hover for all toolbar buttons, options, and table cells.
- [x] Default download directory is `~/Downloads/UDM Downloads/<Category>`, automatically classified by file extension.
- [x] Standalone `UDM_MASTER_ARCHITECTURE_AND_CLONE_GUIDE.md` blueprint document created.
- [x] Unit and audit regression tests pass 100%.
- [x] Application bundle and DMG rebuilt and cleanly installed to `/Applications/Universal Download Manager.app`.
- [x] Top Menu Bar Status Item (`NSStatusItem`): keeps UDM resident in the macOS system status bar showing live aggregate speed and dropdown menu.
- [x] Main window closing hides window (`orderOut:nil`) instead of quitting; Dock click or Menu bar restores main window.
- [x] Auto-Open on Download: Starting a download from any source immediately unhides, activates, and brings UDM confirmation / popout to the front.
- [x] Preferences window redesign: clean form alignment across all 6 tabs with expanded geometry (`640x530`).
- [x] Video floating download trigger: positioned at top-right corner of video player at 20% opacity until hovered, with smooth 100% transition.
- [x] Full format selection menu: supports 8K UHD (4320p), 4K UHD (2160p), 2K QHD (1440p), 1080p, 720p, 480p, 360p, Wave Lossless Audio (.wav), and MP3 (320 kbps).
- [x] Fix false "File Already Exists" conflict alert on active prebuffer downloads via `is_own_download_file()`.
- [x] Automatic URL/Percent decoding across filename extraction pipelines (`%28` ➔ `(`, `%29` ➔ `)`).
- [x] Confirmation dialog geometry widened to `620x260` with clean margins and widened inputs.
- [x] Suppress browser native "This page wants to save" Save As prompt via synchronous `return true` and `suggest()` in `onDeterminingFilename`.
- [x] Fix filename discrepancy (.bin vs .mkv): defer capture to `onDeterminingFilename` to capture true server-negotiated filename.
- [x] Allow real filenames with extensions to update debounced URLs instead of dropping them.
- [x] Add `Content-Disposition` parsing in C++ `DownloadTask` probe with live reactive UI update in `DownloadConfirmationDialog`.
- [x] Strict extension-first categorization: archives (.zip, .rar, .7z) route strictly to Compressed folder, never misclassified as Video even with "Video" in the filename.
- [x] Defer download start until user clicks "Start Download" button: tasks remain queued/ready to eliminate UI freezes and write race conditions.
- [x] Extension unified video presentation: aggregate detected media into ONE card per video; clicking reveals all formats (8K to 360p, WAV, MP3) with clear titles.
