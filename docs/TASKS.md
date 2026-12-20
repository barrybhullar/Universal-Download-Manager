# Task List: YouTube Speed, Duplicate Conflict Resolution & Folder Navigation

## Phase 1: Context & Specification Documents
- [x] Create `PRD.md` defining requirements and acceptance criteria
- [x] Create `ARCHITECTURE.md` documenting system components
- [x] Create `TASKS.md` with phased execution plan
- [x] Create `MEMORY.md` and `DECISIONS.md`

## Phase 2: Open Folder & Open File Implementation
- [x] Implement `onOpenFolderContext` in `MainWindow.mm` to reveal selected file in Finder via `[[NSWorkspace sharedWorkspace] selectFile:inFileViewerRootedAtPath:]`
- [x] Implement `onOpenFileContext` in `MainWindow.mm` to launch selected file via `openURL`
- [x] Add "Open Folder" button on `MainWindow` toolbar (`onOpenFolderClicked`)
- [x] Add "Open Folder" button on `PopoutDownloader.mm` when download is completed

## Phase 3: Duplicate Download Prevention & Resolution System
- [x] Add `find_download_by_url()` and `find_download_by_path()` in `Database`
- [x] Add duplicate callback in `Orchestrator` (`register_duplicate_download_callback`)
- [x] Prevent duplicate simultaneous downloading in `prebuffer_download()`
- [x] Show user alert in `MainWindow` for duplicate downloads:
  * If active: notify and bring existing popout to front
  * If completed: offer Replace, Auto-Rename, Open File, or Cancel
- [x] Add on-disk collision detection in `DownloadConfirmationDialog -onStartClicked`:
  * If file already exists: prompt user for Overwrite / Replace, Auto-Rename (`filename (1).ext`), or Cancel
  * Add automatic unique filename helper `generate_unique_filename()`

## Phase 4: High-Speed YouTube & Video Streaming Engine Optimization
- [x] In `DownloadTask.cpp`:
  * Remove `--no-cookies` argument
  * Add `--extractor-args "youtube:player_client=android,web"` to bypass SABR throttling
  * Add `--throttled-rate 100K` to auto-reconnect dropped connections
  * Set `-N 16` concurrent fragments and high-throughput buffer
  * Use `--cookies-from-browser` if configured in settings
- [x] In `PreferencesWindow.mm`:
  * Add browser cookie selection dropdown for YouTube & Streaming sites
- [x] In `extension/popup.js`:
  * Ensure `pageUrl` is correctly forwarded to `sendToApp`

## Phase 5: Testing & Verification Cascade
- [x] Add test cases to `tests/test_audit_suite.cpp` covering duplicate detection, filename deduplication, and streaming arguments
- [x] Run full test suite (`make test`)
- [x] Run clean build (`make clean && make all`)
- [x] Build DMG (`make dmg`)
- [x] Reinstall to `/Applications/Universal Download Manager.app` (`make install`)
- [x] Verify live binary launch and codesign

## Phase 6: Full-Speed Stability, Persistent TCP Connections & SQLite Transaction Batching
- [x] In `src/storage/Database.cpp`:
  * Wrap `save_segments` in `BEGIN IMMEDIATE TRANSACTION` and `COMMIT TRANSACTION` to eliminate autocommit disk latency.
- [x] In `src/core/DownloadTask.cpp`:
  * Pin each worker thread permanently to its adapter (`adapters_[w % adapters_.size()].name`).
  * Remove `split_largest_segment` aggressive truncation so active connections aren't aborted mid-stream.
  * Only reset curl handles on transport errors (`CURLE_COULDNT_CONNECT`, `CURLE_OPERATION_TIMEDOUT`, `CURLE_RECV_ERROR`), not on normal range completions (`CURLE_OK` or expected chunk boundary).
  * Share open file descriptor across workers during download; perform final sync only at 100% completion.
  * Asynchronously debounce segment persistence to monitoring loop.
  * Implement rolling window speed calculation for stable, non-fluctuating speed reporting.
- [x] Verification Cascade:
  * Run test suite (`make test`)
  * Run clean build (`make clean && make all`)
  * Build DMG (`make dmg`)
  * Replace `/Applications/Universal Download Manager.app` (`make install`)
  * Codesign verification and user reminder.

## Phase 7: Browser Cancellation, File Auto-Pruning, Hover Tooltips & Master Clone Guide
- [x] In `extension/background.js`:
  * Implement `chrome.downloads.onDeterminingFilename` to cancel browser download before Save As prompt.
  * Add full media/doc extensions to default capture list (`MKV MP4 AVI MOV WEBM FLV M4V MP3 FLAC WAV AAC OGG M4A ZIP RAR 7Z TAR GZ ISO DMG PKG EXE MSI BIN APK DEB RPM PDF DOC DOCX XLS XLSX PPT PPTX TORRENT`).
  * Prevent double download triggers between content script, popup, and native download manager.
- [x] In `src/ui/MainWindow.mm`:
  * Auto-prune deleted files: scan completed downloads in `refreshDownloads` and auto-delete if missing from disk.
  * Add tooltips (`setToolTip:`) on all toolbar square buttons showing full title and description.
  * Add tooltips on table view cells for full filename, file path, source URL, exact size, and status.
- [x] In `src/storage/Database.cpp`, `src/core/Orchestrator.cpp`, `src/ui/DownloadConfirmationDialog.mm`:
  * Set default download path to `~/Downloads/UDM Downloads`.
  * Ensure automatic routing to `~/Downloads/UDM Downloads/<Category>` (Video, Audio, Documents, Compressed, Programs, Torrents, General).
- [x] Create `UDM_MASTER_ARCHITECTURE_AND_CLONE_GUIDE.md`:
  * Comprehensive single-file architecture documentation, reverse-engineering guide, protocol spec, and clone instructions.
- [x] Verification Cascade:
  * Run test suite (`make test`)
  * Run clean build (`make clean && make all`)
  * Build DMG (`make dmg`)
  * Reinstall to `/Applications/Universal Download Manager.app` (`make install`)
  * Codesign check and user reminder.

## Phase 8: Menu Bar Status Item & Auto-Open on Download
- [x] In `src/ui/MainWindow.h` & `src/ui/MainWindow.mm`:
  * Add `NSStatusItem* _statusItem` to top macOS menu bar (`[NSStatusBar systemStatusBar]`).
  * Display UDM icon and real-time aggregate download speed in top bar when downloading.
  * Add menu bar status dropdown menu:
    - Show Main Window
    - Status: Live download speed & active count
    - Add Download URL...
    - Open Downloads Folder
    - Pause All Downloads / Resume All Downloads
    - Preferences...
    - Quit Universal Download Manager
  * Implement `windowShouldClose:` in `MainWindowController`: hides main window (`[self.window orderOut:nil]`) instead of terminating when red close button is clicked, keeping UDM resident in the menu bar.
  * Implement `showMainWindow` method to unhide, activate, and bring main window to front.
  * In `showConfirmationForDownloadId`, `openPopoutForDownloadId`, and duplicate detection: ensure `[NSApp unhide:nil]`, `[NSApp activateIgnoringOtherApps:YES]`, and windows are brought to key and front immediately when any download starts.
- [x] In `src/main.mm`:
  * Implement `applicationShouldHandleReopen:hasVisibleWindows:` on `AppDelegate` to call `[_mainController showMainWindow]` when user clicks the Dock icon.
- [x] Verification Cascade:
  * Run test suite (`make test`).
  * Run clean build (`make clean && make all`).
  * Build DMG (`make dmg`).
  * Reinstall to `/Applications/Universal Download Manager.app` (`make install`).
  * Codesign verification and user reminder.

## Phase 9: Settings UI Alignment, Video Top-Corner Floating Trigger (20% Opacity) & 8K/WAV/MP3 Formats
- [x] In `src/ui/PreferencesWindow.mm`:
  * Expand window dimensions from cramped `580x430` to `640x530` with `_tabView` at `NSMakeRect(20, 60, 600, 445)`.
  * Fix all misalignments across General, Connection, Save To, Downloads, File Types, and Streaming tabs.
  * Form-align labels and controls with consistent left margins (`x=24`), label widths, control widths, and vertical row heights (34-38px) preventing overlapping.
  * Add 8K UHD (`4320p`), 4K UHD (`2160p`), and 2K QHD (`1440p`) to Streaming Default Quality dropdown options.
- [x] In `extension/content.js`:
  * Position floating video download button at the top-right corner of video elements (`top: rect.top + 12px; right: ...`).
  * Set default resting opacity to 20% (`opacity: 0.20`), transitioning to 100% on mouse hover (`:hover`) or when dropdown is open (`.dropdown-open`).
  * Show complete format list on click: 8K UHD (4320p), 4K UHD (2160p), 2K QHD (1440p), 1080p, 720p, 480p, 360p, Wave Lossless Audio (.wav), High Quality MP3 (320 kbps), and M4A.
- [x] In `src/core/DownloadTask.cpp`:
  * Support `4320p` / `8k` in resolution extraction parser (`max_h = 4320`).
- [x] Verification Cascade:
  * Run test suite (`make test`).
  * Run clean build (`make clean && make all`).
  * Build DMG (`make dmg`).
  * Reinstall to `/Applications/Universal Download Manager.app` (`make install`).
  * Codesign check and user reminder.
## Phase 10: False "File Already Exists" Bug Fix, URL/Percent Decoding & Confirmation Dialog Layout Polish
- [x] In `src/core/Orchestrator.hpp` & `src/core/Orchestrator.cpp`:
  * Implement `is_own_download_file(id, filepath)` to determine if a file on disk belongs to the actively prebuffering task.
  * Implement `url_decode()` for cleaning percent-encoded characters (`%28` ➔ `(`, `%29` ➔ `)`, `%20` ➔ space, `%5B` ➔ `[`, `%5D` ➔ `]`) from URL filenames in `clean_filename_from_url` and `prebuffer_download`.
- [x] In `src/ui/DownloadConfirmationDialog.mm`:
  * Fix false "File Already Exists" conflict alert by checking `!is_own_download_file` before prompting user with Overwrite / Rename dialog.
  * Clean filename with `stringByRemovingPercentEncoding` on initialization.
  * Expand dialog geometry to `620x260` with clean margins, widened input fields (`478px`), and aligned buttons.
- [x] In `extension/background.js`:
  * Apply `decodeURIComponent` to intercepted download filenames.
- [x] Verification Cascade:
  * Run test suite (`make test`).
  * Run clean build (`make clean && make all`).
  * Build DMG (`make dmg`).
  * Reinstall to `/Applications/Universal Download Manager.app` (`make install`).
  * Codesign check and user reminder.

## Phase 11: Browser Dialog Suppression, Real Filename Sync (.mkv vs .bin), and Content-Disposition Detection
- [x] In `extension/background.js`:
  * Fix `onDeterminingFilename`: make listener synchronous, return `true` to signal async handling to Chrome, call `suggest({ filename: ... })` immediately after `cancel()` to cleanly terminate browser Save As dialog.
  * Stop premature interception in `onCreated`: only cancel if previously marked cancelled or from UDM. Do not send unparsed empty filename from `onCreated`.
  * Update `sendDownloadToApp` deduplication: allow incoming requests with real extensions to update/override generic `.bin` requests.
- [x] In `src/net/ExtensionBridge.cpp` & `src/core/Orchestrator.cpp`:
  * If `/add-download` receives an updated real filename for a pending task with a generic `.bin` name, update the task record and auto-suggest category.
- [x] In `src/core/DownloadTask.cpp` & `src/core/DownloadTask.hpp`:
  * Add `Content-Disposition` header parsing in `probe_header_cb`.
  * In `probe_remote_file()`: if filename is generic fallback (`download_*.bin`), execute probe to extract real filename from server response headers.
- [x] In `src/ui/DownloadConfirmationDialog.mm`:
  * In `pollTaskStatus`: detect when task's filename changes from generic fallback to real filename, update UI fields and category dropdown dynamically.
- [x] Verification Cascade:
  * Run test suite (`make test`).
  * Run clean build (`make clean && make all`).
  * Build DMG (`make dmg`).
  * Reinstall to `/Applications/Universal Download Manager.app` (`make install`).
  * Codesign check and user verification.


## Phase 12: Strict Extension-First Categorization, Start Button Activation & Unified Video Format Selector
- [x] In `src/core/Orchestrator.cpp` & `src/ui/DownloadConfirmationDialog.mm`:
  * Rewrite `get_category()` and `detectCategoryForFilename()` to strictly extract and evaluate file extensions first.
  * Archives (`.zip`, `.rar`, `.7z`, `.tar`, `.gz`, `.bz2`, `.xz`, `.iso`, `.zst`, `.cab`) MUST go to `Compressed` folder; eliminate substring `find("video")` false matches on archive files.
- [x] In `src/core/Orchestrator.cpp`:
  * Modify `prebuffer_download()`: do NOT call `task->start(...)` before user confirms. Set status to `"queued"`.
  * In `commit_download()`: start `task->start(...)` ONLY when user presses "Start Download", preventing disk contention and UI freezing.
  * If no UI callback is attached (headless/test environment), trigger auto-commit for test suites.
- [x] In `extension/background.js`, `extension/popup.html`, and `extension/popup.js`:
  * Aggregate detected media by video/page ID into ONE item per video with clear, clean title.
  * In popup UI: clicking on the video card expands all available formats (8K UHD, 4K UHD, 2K QHD, 1080p, 720p, 480p, 360p, Lossless WAV, 320k MP3, M4A) with clear quality labels and file sizes.
  * Clicking any format dispatches download to UDM with clear title and chosen quality.
- [x] Verification Cascade:
  * Run test suite (`make test`).
  * Run clean build (`make clean && make all`).
  * Build DMG (`make dmg`).
  * Reinstall to `/Applications/Universal Download Manager.app` (`make install`).
  * Codesign check and user verification.


## Phase 13: Browser Restart Historical Download Suppression & Confirmation Dialog Debouncing
- [x] In `extension/background.js`:
  * Add `const sessionStartTime = Date.now();` to record extension launch time.
  * Persist `cancelledDownloadIds` in `chrome.storage.local` (`udm_cancelled_ids`) across browser restarts.
  * In `shouldCaptureDownload()`:
    - Reject historical downloads where `itemStartTime < sessionStartTime - 3000ms` or older than 15s.
    - Reject non-in-progress downloads (`state !== 'in_progress'`), errored downloads, and finished downloads.
    - Reject downloads already present in `cancelledDownloadIds`.
  * In `onDeterminingFilename` and `onCreated`: immediately suppress restored/cancelled downloads and call `suggest()` without dispatching to UDM.
- [x] In `src/core/Orchestrator.cpp`:
  * In `prebuffer_download()`: check database for existing download records by URL; if already in database as `"downloading"`, `"queued"`, `"connecting"`, or `"paused"`, return existing task ID instead of creating duplicate task.
- [x] In `src/ui/DownloadConfirmationDialog.h` & `src/ui/DownloadConfirmationDialog.mm`:
  * Expose `@property (nonatomic, readonly) std::string downloadId;` and `@property (nonatomic, readonly) std::string url;`.
  * In `windowWillClose:`: discard task and notify delegate `downloadDidCancelWithId:`.
- [x] In `src/ui/MainWindow.mm`:
  * Add `NSMutableDictionary<NSString*, DownloadConfirmationDialog*>* _activeConfirmations;`.
  * In `showConfirmationForDownloadId`: if a dialog is already open and visible for that download ID or URL, bring the existing window to front and focus instead of creating duplicate stacked windows.
  * Cleanly remove dialog from `_activeConfirmations` upon start, save later, cancel, or window close.
- [x] Verification Cascade:
  * Run test suite (`make test`).
  * Run clean build (`make clean && make all`).
  * Build DMG (`make dmg`).
  * Reinstall to `/Applications/Universal Download Manager.app` (`make install`).
  * Codesign check and user verification.


## Phase 14: Authenticated Web Document Filename Resolution (Google Sheets/Docs, Cookies & Async Probing)
- [x] In `extension/manifest.json`:
  * Add `"cookies"` permission.
- [x] In `extension/background.js`:
  * In `webRequest.onHeadersReceived`: implement `parseContentDispositionFilename()` and track `capturedHeaderMap` for all HTTP responses (PDF, docs, archives).
  * In `onDeterminingFilename`: extract `downloadItem.filename` before cancellation, fall back to `capturedHeaderMap` or query format (`format=pdf`) + tab title.
  * Retrieve session cookies via `chrome.cookies.getAll({ url })` and forward `cookies`, `userAgent`, `referer` to UDM.
- [x] In `src/net/ExtensionBridge.cpp`:
  * Parse `cookies`, `userAgent`, and `referer` from `/add-download` payload and forward to orchestrator.
- [x] In `src/core/Orchestrator.cpp`:
  * In `clean_filename_from_url()`: extract `format=`, `export=`, and `type=` query params, returning `Document_<ts>.<ext>` categorized into `Documents`.
  * Pass `cookies`, `user_agent`, `referer` to `DownloadTask`.
- [x] In `src/core/DownloadTask.hpp` & `src/core/DownloadTask.cpp`:
  * Store and apply `cookies_`, `user_agent_`, `referer_` to `curl` handles for authenticated downloads.
  * Add `async_probe()` to run a non-destructive background header probe immediately upon prebuffering, populating exact file size and `Content-Disposition` filename while the confirmation dialog is open.
- [x] In `src/ui/DownloadConfirmationDialog.mm`:
  * Allow `pollTaskStatus()` to reactively update filename, category, and size when background probe finishes.
- [x] Verification Cascade:
  * Run test suite (`make test`).
  * Run clean build (`make clean && make all`).
  * Build DMG (`make dmg`).
  * Reinstall to `/Applications/Universal Download Manager.app` (`make install`).
  * Codesign check and user verification.


## Phase 15: Draggable On-Video Download Widget, Side Positioning & Movable Close Button
- [x] In `extension/content.js`:
  * Default position: move from video top (`rect.top + 12`) to the right side (lower-middle at ~55% video height), strictly avoiding video title/header and bottom playback controls.
  * Wrap widget in `.udm-pill-wrapper` containing drag grip handle, download icon pill (`.udm-icon-pill`), and attached close button (`.udm-pill-close`), ensuring the download button and close button move together as one cohesive unit.
  * Implement click-and-hold drag-and-drop (`mousedown`, `mousemove`, `mouseup`) with cursor feedback (`grab` / `grabbing`) and viewport clamping.
  * Differentiate drag vs click: suppress dropdown toggling on drag release, but toggle smoothly on direct click.
  * Connect close button (`.udm-pill-close`) to dismiss and hide widget for the video session.
  * Add automatic dropdown overflow detection: expand upwards (`.open-up`) when in lower viewport half, and align left (`.align-left`) when near left boundary.
  * Persist custom dragged offset/ratio across video transitions and page scrolling.
  * Maintain 20% idle opacity, transitioning to 100% on hover, drag, and open dropdown.
- [x] Verification Cascade:
  * Run test suite (`make test`).
  * Run clean build (`make clean && make all`).
  * Build DMG (`make dmg`).
  * Reinstall to `/Applications/Universal Download Manager.app` (`make install`).
  * Codesign check and user verification.


## Phase 16: Singleton Floating Download Trigger & Active Player Attachment
- [x] In `extension/content.js`:
  * Enforce strict singleton pattern: exactly ONE `#udm-singleton-bar` in the entire DOM; prune any legacy or duplicate `.udm-video-trigger-container` elements.
  * Dynamically attach singleton bar to `currentTargetMedia`: update positioning and dropdown formats only for the currently active/hovered player.
  * Only activate on user interaction: `play` event or `mouseenter` on player containers; do NOT spawn buttons for paused media elements on page load.
  * Enforce minimum visible dimensions (`rect.width >= 160 && rect.height >= 90`) to filter out tiny background audio, preview thumbnails, and tracking tags.
  * In message listeners (`YOUTUBE_FORMATS_DETECTED`, `MEDIA_DETECTED`, `mediaDetected`), update singleton bar without creating redundant DOM nodes.
  * Connect close button to hide singleton bar and mark active media dismissed.
- [x] Verification Cascade:
  * Run test suite (`make test`).
  * Run clean build (`make clean && make all`).
  * Build DMG (`make dmg`).
  * Reinstall to `/Applications/Universal Download Manager.app` (`make install`).
  * Codesign check and user verification.


## Phase 17: Multi-Origin Cookie Aggregation, Browser Headers, and Cloudflare Fallback Bypass
- [x] In `extension/background.js`:
  * Implement `getComprehensiveCookies(downloadUrl, referrerUrl)`: query direct URL, active tab / referrer URL, and root domain to ensure `cf_clearance` and session tokens are captured.
  * In `onDeterminingFilename`: if `downloadItem.referrer` is empty, fallback to active tab URL (`tab.url`).
  * Pass full merged cookies, active tab referer, and browser user agent to UDM.
  * Support browser-native download bypass endpoint and `bypassedUrls` map.
- [x] In `extension/content.js`:
  * Add `Alt` key bypass listener: holding `Alt` when clicking any link lets the native browser handle the download without UDM interception.
- [x] In `src/core/DownloadTask.cpp`:
  * Inject standard modern browser headers (`Sec-CH-UA`, `Sec-Fetch-*`, `Accept`, `Accept-Language`, `Upgrade-Insecure-Requests`) into all `probe_remote_file()` and `download_segment()` requests.
  * Fallback from `HEAD` to `Range: bytes=0-0` GET if probe receives 403 or 405.
  * Detect fatal HTTP 403/401 errors: break worker retry loop after repeated auth rejections and set task status to `error` with detailed message.
- [x] In `src/ui/PopoutDownloader.mm`:
  * When download fails with HTTP 403 / Cloudflare Challenge, display clear status message and "Download in Browser" button.
- [x] Verification Cascade:
  * Run test suite (`make test`).
  * Run clean build (`make clean && make all`).
  * Build DMG (`make dmg`).
  * Reinstall to `/Applications/Universal Download Manager.app` (`make install`).
  * Codesign check and user verification.


## Phase 18: Master Extension ON/OFF Switch & Comprehensive File Download Detection
- [x] In `extension/popup.html`:
  * Add a prominent Master Extension ON/OFF toggle switch banner at the top of the popup with status pill ("EXTENSION ACTIVE" / "EXTENSION PAUSED").
  * Add a dedicated "Detected Page Downloads & Files" section that displays all downloadable archive/software files on the active tab with 1-click download button.
  * Polish layout, typography, and contrast for the master switch.
- [x] In `extension/popup.js`:
  * Wire master toggle switch to `chrome.storage.local` setting `extensionEnabled` (default: `true`).
  * Fix `autoCapture: true` default in `chrome.storage.local.get`.
  * Implement active tab DOM link scanner in popup (`chrome.tabs.sendMessage({ action: 'getPageDownloadLinks' })`) to display detected downloadable files (.zip, .rar, .7z, .dmg, .iso, .pdf, .exe, etc.).
- [x] In `extension/background.js`:
  * Enforce master `extensionEnabled` check: if disabled, bypass all interception in `shouldCaptureDownload`, `onDeterminingFilename`, and `onCreated`, letting Chrome handle all downloads natively.
  * Update toolbar icon badge dynamically: display red `"OFF"` when disabled, and clear/count when enabled.
  * Fix `isBypassed(url)`: eliminate broad prefix matching (`u.startsWith(url)`), use exact clean URL matching, and consume (delete) the bypass entry upon use.
  * Clean up cookie domain querying in `getComprehensiveCookies` (remove leading dot).
- [x] In `extension/content.js`:
  * Check `extensionEnabled`: when disabled, hide floating video button and do not intercept link clicks.
  * Implement message listener for `'getPageDownloadLinks'` to scan `document.querySelectorAll('a[href]')` for downloadable extensions and return clean items to popup.
- [x] Verification Cascade:
  * Run test suite (`make test`).
  * Run clean build (`make clean && make all`).
  * Build DMG (`make dmg`).
  * Reinstall to `/Applications/Universal Download Manager.app` (`make install`).
  * Codesign check and user verification.


## Phase 19: Fail-Safe Browser Download Interception & Elimination of DOM Click Hijacking
- [x] In `extension/content.js`:
  * Remove `e.preventDefault()` and `e.stopPropagation()` from normal HTTP/HTTPS links so webpage scripts, single-page navigation, and browser requests proceed natively.
  * Retain `magnet:?xt=` handling and Alt-key browser bypass.
- [x] In `extension/background.js`:
  * Implement fail-safe download handshake: only cancel the native Chrome download after `sendDownloadToApp` confirms successful acceptance by UDM.
  * If UDM desktop app is unreachable or fails, fallback to Chrome native download via `suggest()` so downloads never fail.
- [x] In `src/core/Orchestrator.cpp`:
  * Re-fire `new_download_request_cb_` when existing tasks are in status `queued`, `paused`, or `error` so user clicks always bring up the download confirmation dialog.
- [x] In `src/ui/DownloadConfirmationDialog.mm`:
  * Add a prominent "Download in Browser" button directly to the confirmation dialog for instant 1-click fallback.
  * Update size label to show error state if server rejects with 403 or auth required.
- [x] In `src/ui/MainWindow.mm`:
  * Guarantee `registerCallbacks` is called directly during `initWithOrchestrator:`.
- [x] Verification Cascade:
  * Run test suite (`make test`).
  * Run clean build (`make clean && make all`).
  * Build DMG (`make dmg`).
  * Reinstall to `/Applications/Universal Download Manager.app` (`make install`).
  * Restart running UDM application bundle.
  * Codesign check and user verification.


## Phase 29: Vibe Coding Unification, Security Hardening & Extension Auto-Launch (Completed)
- [x] Consolidate canonical Vibe Coding docs into `docs/` and create `docs/DESIGN.md`.
- [x] Harden `ExtensionBridge.cpp` CORS allowlist, URL scheme validation, and `weakly_canonical` path traversal checks.
- [x] Move build objects to `build/obj/`, sync version to `2.1.1`, and expand `make test` with security & extension checks.
- [x] Implement `udm_native_host` + `scripts/install_native_host.sh` + `ensureAppRunning()` in `extension/background.js`.
- [x] Implement icon-only macOS menu bar item (U + download arrow template `NSImage`) in `src/ui/MainWindow.mm`.
- [x] Rebuild `build/UniversalDownloaderManager.dmg` and install to `/Applications`.

## Phase 30: Windows PC Port & Zero-Server Auto-Updater (Planned)
- [ ] Add `CMakeLists.txt` + `vcpkg.json` for cross-platform macOS & Windows builds (`curl`, `sqlite3`, `libtorrent`, `openssl`).
- [ ] Add `SocketCompat.hpp` (Winsock2 vs POSIX) in `src/net/ExtensionBridge.cpp`.
- [ ] Add Windows adapter enumeration (`GetAdaptersAddresses`) in `src/core/NetworkInterface.cpp`.
- [ ] Add `#ifdef _WIN32` (`CreateProcessW` + Windows Registry installer) in `src/net/udm_native_host.cpp`.
- [ ] Implement Windows UI layer (Qt 6 Widgets or Win32/WinUI 3) with system tray icon (`QSystemTrayIcon` / `Shell_NotifyIconW`).
- [ ] Implement zero-server auto-updater (GitHub Releases API + `libcurl` + OpenSSL SHA-256 verification).
- [ ] Set up GitHub Actions `.github/workflows/build-windows.yml` (`windows-latest`) to build, test, and package `UDM-Setup-x64.exe`.
