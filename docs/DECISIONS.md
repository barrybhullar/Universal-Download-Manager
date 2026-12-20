# Architecture Decision Records (ADRs)

### ADR-001: Automatic Header Dependency Tracking
- **Date**: 2026-10-21
- **Status**: Accepted & Implemented
- **Context**: Incremental compilation previously caused ODR / struct layout mismatches resulting in `EXC_BAD_ACCESS (SIGBUS)` on app launch.
- **Decision**: Embed `-MMD -MP` flags and `-include $(OBJS:.o=.d)` in `Makefile` to force automatic recompilation whenever `.hpp` or `.h` files change.

### ADR-002: YouTube SABR Rate-Limiting Bypass Strategy
- **Date**: 2026-10-21
- **Status**: Accepted
- **Context**: YouTube throttles web player clients down to ~20–100 KB/s using SABR streaming tokens. Passing `--no-cookies` worsens throttling by triggering anonymous bot heuristics.
- **Decision**: Configure `yt-dlp` in `DownloadTask.cpp` with `--extractor-args "youtube:player_client=android,web"`, `--throttled-rate 100K`, `-N 16`, and remove `--no-cookies`. Enable optional browser cookie import (`--cookies-from-browser`).

### ADR-003: Non-Destructive Duplicate Download Handling
- **Date**: 2026-10-21
- **Status**: Accepted
- **Context**: Adding duplicate URLs previously started redundant parallel downloads, and duplicate filenames on disk were silently overwritten.
- **Decision**: Implement a two-tiered conflict resolution:
  1. *Active Duplicate*: Intercept at Orchestrator level; notify user and focus existing task popout.
  2. *Completed / Disk Conflict*: Intercept at Confirmation Dialog and Orchestrator; prompt user with options (Replace, Auto-Rename `(1)`, Open File, Cancel).

### ADR-004: Persistent TCP Connection Preservation & Zero-Thrash Piece Processing
- **Date**: 2026-10-21
- **Status**: Accepted
- **Context**: Speeds dropped from 150 MB/s to 20–30 MB/s around 25% progress due to:
  1. Workers switching between `en0` and `en7` on each chunk, forcing `CURLOPT_INTERFACE` resets and socket teardown.
  2. `CURLE_WRITE_ERROR` on normal range completion mistakenly triggering `curl_easy_cleanup` instead of keeping the connection pool warm.
  3. Dynamic segment splitting prematurely truncating active workers' byte boundaries mid-flight, killing TCP cwnd.
  4. Synchronous unbatched SQLite transactions and per-chunk `fsync` freezing NVMe disk pipelines.
- **Decision**:
  1. Pin each worker thread to a dedicated network adapter for its entire lifetime.
  2. Only clean up / reset curl handles on actual network transport failures (e.g. timeout, connection lost), never on normal range boundaries.
  3. Prohibit mid-stream truncation of active worker ranges; idle workers wait or pick up truly failed chunks.
  4. Wrap SQLite segment persistence in `BEGIN IMMEDIATE TRANSACTION` / `COMMIT`, debounced asynchronously to the monitoring loop.
  5. Share open file descriptor across worker `pwrite` calls, eliminating per-chunk file open/close and blocking `fsync`.

### ADR-005: Chrome Extension Download Interception via `onDeterminingFilename`
- **Date**: 2026-10-21
- **Status**: Accepted
- **Context**: When a user clicked to download a file, UDM's confirmation window opened, but the browser simultaneously prompted its own "Save As" window or continued downloading in the browser.
- **Decision**: Register `chrome.downloads.onDeterminingFilename` in `extension/background.js`. When a download is captured or sent to UDM, immediately call `chrome.downloads.cancel(downloadItem.id)` and `chrome.downloads.erase({id: downloadItem.id})` before Chrome displays the file picker or writes bytes to disk.

### ADR-006: Auto-Pruning of Externally Deleted Downloads
- **Date**: 2026-10-21
- **Status**: Accepted
- **Context**: When files were moved to Trash or deleted in Finder, completed entries remained in UDM's table view.
- **Decision**: Add periodic disk verification in `refreshDownloads`. For completed downloads, if `std::filesystem::exists(full_path)` is false, automatically call `_orchestrator->delete_download(id, false)` to keep the UI in sync with the filesystem.

### ADR-007: Categorized Storage Hierarchy in `~/Downloads/UDM Downloads`
- **Date**: 2026-10-21
- **Status**: Accepted
- **Context**: User requested automatic organization into a dedicated "UDM Downloads" folder partitioned by category (Documents, Video, Audio, Compressed, Programs, Torrents).
- **Decision**: Set default base download path to `~/Downloads/UDM Downloads`. Automatically append the detected category subfolder and ensure directory existence prior to file allocation.

### ADR-008: macOS Top Menu Bar Status Item & Auto-Open Behavior
- **Date**: 2026-10-21
- **Status**: Accepted
- **Context**: The user requires UDM to run in the macOS top menu bar (`NSStatusBar.systemStatusBar`), keep running in the background when the main window is closed, and automatically open/bring UDM to the front whenever a download is initiated from any source.
- **Decision**:
  1. Add `NSStatusItem` in `MainWindowController` with system symbol `arrow.down.circle` and live aggregate speed display (`%.1f MB/s`).
  2. Provide a full macOS status dropdown menu: Show Main Window, status info, Add URL, Open Downloads Folder, Pause/Resume All, Preferences, and Quit.
  3. Implement `windowShouldClose:` returning `NO` and calling `orderOut:nil` so closing the main window hides it while UDM remains active in the menu bar.
  4. Implement `applicationShouldHandleReopen:hasVisibleWindows:` on `AppDelegate` to restore the window on Dock click.
  5. In `showConfirmationForDownloadId`, `openPopoutForDownloadId`, and duplicate handlers, call `[NSApp unhide:nil]`, `[NSApp activateIgnoringOtherApps:YES]`, and `orderFrontRegardless` to ensure UDM immediately pops to the front when a download starts.

### ADR-009: Preferences Form Alignment & Floating Video Trigger Ergonomics
- **Date**: 2026-10-22
- **Status**: Accepted
- **Context**: Preferences window controls were cramped and misaligned within a 430px height window. In the browser extension, the floating video download button lacked subtle resting opacity and format selection up to 8K and WAV.
- **Decision**:
  1. Expand Preferences window to `640x530` with `_tabView` at `NSMakeRect(20, 60, 600, 445)`, standardizing a two-column form layout across all 6 tabs with 34-38px row intervals.
  2. Anchor the browser extension video button at the top-right corner of video elements with `opacity: 0.20` resting state, transitioning to `opacity: 1.0` on `:hover` or dropdown open.
  3. Support full multi-format selection: 8K UHD (4320p), 4K UHD (2160p), 2K QHD (1440p), 1080p, 720p, 480p, 360p, Wave Lossless Audio (.wav), and MP3 (320 kbps).

### ADR-010: Disambiguation of Active Prebuffer File vs. Disk Conflict & URL Decoding
- **Date**: 2026-10-22
- **Status**: Accepted
- **Context**: Clicking "Start Download" on the Download Confirmation Dialog triggered a false "File Already Exists" alert because the download task had already begun prebuffering the file to disk at line speed. Furthermore, filenames extracted from URLs retained raw percent-encoding (`%28`, `%29`, etc.).
- **Decision**:
  1. Add `is_own_download_file(id, filepath)` in `Orchestrator`.
  2. In `DownloadConfirmationDialog::onStartClicked`, check `!is_own_download_file` before alerting for on-disk file conflicts, preventing false collision warnings on the task's own prebuffered buffer file.
  3. Implement comprehensive URL decoding across `Orchestrator::clean_filename_from_url`, `prebuffer_download`, `DownloadConfirmationDialog`, and `extension/background.js` using `url_decode()` and `decodeURIComponent`.
  4. Expand confirmation dialog geometry to `620x260` for clean margins and unclipped text.

### ADR-011: Browser Dialog Suppression, Filename Synchronization (.mkv vs .bin), and Content-Disposition Detection
- **Date**: 2026-10-22
- **Status**: Accepted
- **Context**: When downloading files from CDN/worker links (e.g., Cloudflare Workers):
  1. Chrome displayed its native "This page wants to save" Save As dialog simultaneously with UDM.
  2. UDM showed a generic fallback filename `download_*.bin` in the dialog, whereas the browser knew the actual filename (`Kattalan.2026.2160p.4K.MMAX.WEB.mkv`).
  - **Root Cause**:
    1. In Chrome Extension API, `chrome.downloads.onDeterminingFilename` listener was declared `async`, returning a Promise. Chrome requires returning boolean `true` synchronously to await `suggest()`. Without synchronous `return true`, and without calling `suggest({ filename: ... })` when cancelling, Chrome defaults to opening its native "Save As" file picker.
    2. `chrome.downloads.onCreated` fires before HTTP headers are received, when `downloadItem.filename` is empty `""`. `onCreated` dispatched this empty name to UDM, causing UDM to generate `download_*.bin`. Then, `sendDownloadToApp`'s 5s debounce dropped the subsequent `onDeterminingFilename` call containing the real `.mkv` filename.
- **Decision**:
  1. In `extension/background.js`:
     - Make `onDeterminingFilename` listener synchronous and return `true` immediately to await async resolution.
     - Call `suggest({ filename: downloadItem.filename || 'download' })` immediately after `chrome.downloads.cancel(downloadItem.id)`, cleanly closing Chrome's download dialog state machine.
     - Restrict `onCreated` from sending unparsed/empty filenames when `onDeterminingFilename` is supported.
     - In `sendDownloadToApp`, allow incoming requests with genuine file extensions (`.mkv`, `.mp4`, etc.) to update and override generic `.bin` requests rather than debouncing them.
  2. In `DownloadTask.cpp`: Add `Content-Disposition` header parsing in probe headers and dynamically update fallback filenames.
  3. In `DownloadConfirmationDialog.mm`: Dynamically observe task record filename updates via `pollTaskStatus` and update UI and destination folder.

### ADR-013: Suppression of Restored Historical Downloads & Confirmation Dialog Debouncing
- **Date**: 2026-10-25
- **Status**: Accepted & Implemented
- **Context**:
  1. When restarting the web browser, users experienced a flood of 10+ tiled "Download File Info" confirmation dialogs for historical downloads that were already completed or deleted in previous sessions (`June 2026 - Sheet3.pdf`, `Bi-Desk-Mac (1).dmg`, `The_Paradise_(2025)...`, `Bi-Desk-Setup.exe`, `download_40806.bin`, etc.).
  - **Root Cause**:
    1. Chromium fires `chrome.downloads.onCreated` and/or `chrome.downloads.onDeterminingFilename` during browser startup to restore interrupted, cancelled, or unfinished items from its internal SQLite downloads database.
    2. In `extension/background.js`, `cancelledDownloadIds` was stored in an ephemeral in-memory `Set()` that reset to empty upon browser restart.
    3. `shouldCaptureDownload` had zero validation on `downloadItem.startTime`, `downloadItem.state`, or `downloadItem.error`. With `autoCapture: true`, every restored download evaluated to `true`, dispatching `POST /add-download` to UDM in a burst.
    4. In `MainWindow.mm`, `showConfirmationForDownloadId` allocated a new `DownloadConfirmationDialog` for every request, overwriting `_activeConfirmation` without checking if a dialog was already visible for that download ID or URL, causing 10 separate dialog windows to open across the desktop.
- **Decision**:
  1. In `extension/background.js`:
     - Record `const sessionStartTime = Date.now();` upon extension/worker initialization.
     - Persist `cancelledDownloadIds` to `chrome.storage.local` (`udm_cancelled_ids`) so cancelled IDs survive browser restarts.
     - In `shouldCaptureDownload`:
       - If `downloadItem.startTime` is older than `sessionStartTime - 3000ms` or older than 15s from current time, immediately reject as a restored/historical download.
       - Strictly require `state === 'in_progress'` and `!downloadItem.error` and `!downloadItem.endTime`.
       - Filter out items already present in `cancelledDownloadIds`.
     - In `onDeterminingFilename` and `onCreated`: immediately suppress restored/cancelled downloads and call `suggest()` without dispatching to UDM.
  2. In `src/core/Orchestrator.cpp`:
     - In `prebuffer_download`, query database for existing downloads by URL regardless of on-disk presence; if in status `"downloading"`, `"queued"`, `"connecting"`, or `"paused"`, return existing task ID rather than duplicating.
  3. In `src/ui/MainWindow.mm`:
     - Track active dialogs via `NSMutableDictionary<NSString*, DownloadConfirmationDialog*>* _activeConfirmations`.
     - In `showConfirmationForDownloadId`: if a dialog is already open and visible for that download ID or URL, bring the existing window to the front and make key instead of creating duplicate stacked windows.
     - Remove dialog from `_activeConfirmations` upon start, save later, cancel, or window close (`windowWillClose:`).

### ADR-014: Authenticated Web Document Filename Resolution (Google Sheets/Docs, Cookies & Real-time Async Probing)
- **Date**: 2026-10-26
- **Status**: Accepted & Implemented
- **Context**:
  - When downloading/exporting a document from Google Sheets or Google Docs (`/export?format=pdf`), Free Download Manager correctly detected `Total Payment #2 - Copy of Summery.pdf`, whereas UDM showed `download_617199.bin` in category `Programs` with file size `Estimating size...`.
  - **Root Cause**:
    1. Google Sheets and Google Docs downloads require active browser session cookies. Without cookies, probing the export URL redirects to Google Accounts login HTML (`302 Found`), causing file size probe to fail.
    2. In `extension/background.js`, `chrome.webRequest.onHeadersReceived` only inspected video/audio mime types and completely ignored document headers (`Content-Disposition: attachment; filename="Total Payment #2 - Copy of Summery.pdf"`).
    3. In `onDeterminingFilename`, `downloadItem.filename` was extracted after `cancel()`, which in Chromium can clear the suggested filename, and did not forward browser session cookies to UDM.
    4. In `src/core/Orchestrator.cpp::clean_filename_from_url()`, query strings like `format=pdf` or `export=pdf` were ignored, causing URLs with `/export?format=pdf` to default to `download_<ts>.bin` in `Programs`.
    5. In `DownloadTask`, `probe_remote_file()` was only called inside `run()` after the user clicked "Start Download", leaving the confirmation dialog stuck on `Estimating size...`.
- **Decision**:
  1. In `extension/manifest.json`: Add `"cookies"` permission.
  2. In `extension/background.js`:
     - In `webRequest.onHeadersReceived`: parse `Content-Disposition` (RFC 5987 / RFC 6266 `filename*=` and `filename=`), `Content-Type`, and `Content-Length` for all requests and store in `capturedHeaderMap`.
     - In `onDeterminingFilename`: extract filename before cancellation, fall back to `capturedHeaderMap` or query format (`format=pdf`) + tab title, extract session cookies via `chrome.cookies.getAll({ url })`, and forward `cookies`, `userAgent`, and `referer` to UDM.
  3. In `src/net/ExtensionBridge.cpp`: parse `cookies`, `userAgent`, and `referer` from `/add-download` payload.
  4. In `src/core/Orchestrator.cpp`:
     - In `clean_filename_from_url()`: extract `format=`, `export=`, and `type=` query params, recognizing `pdf`, `xlsx`, `docx`, `csv`, `zip`, etc., returning `Document_<ts>.<ext>` categorized into `Documents`.
  5. In `src/core/DownloadTask`:
     - Store and inject `cookies_`, `user_agent_`, and `referer_` into `curl` handles for authenticated downloads.
     - Add `async_probe()` to run a non-destructive background header probe immediately upon prebuffering, populating exact file size and `Content-Disposition` filename while the confirmation dialog is open.
  6. In `src/ui/DownloadConfirmationDialog.mm`: dynamically update filename, category, destination folder, and file size in `pollTaskStatus()`.

### ADR-015: Draggable On-Video Download Widget, Side Positioning & Movable Close Button
- **Date**: 2026-10-27
- **Status**: Accepted & Implemented
- **Context**:
  - The floating video download trigger in `extension/content.js` was statically anchored at `rect.top + 12`, directly obscuring YouTube and web player top headers (video title, channel profile, watch later, share).
  - Users could not reposition the button by clicking and holding (dragging), and there was no persistent dismiss/close button attached to the floating pill that moved along with it.
- **Decision**:
  1. Default Placement on the Side:
     - Relocate default position to the video's side (lower-middle vertical positioning at `rect.top + (rect.height * 0.55) - 18px`, aligned on the right edge `window.innerWidth - rect.right + 14px`).
     - Enforce minimum and maximum safe zones (`minSafeTop`: 20% / 65px below top; `maxSafeTop`: 15% / 60px above bottom controls) so it never obscures top titles or bottom playback controls.
  2. Cohesive Movable Unit with Close Button:
     - Restructure `.udm-pill-wrapper` to encompass a drag grip handle, the download icon pill (`.udm-icon-pill`), and an attached close button (`.udm-pill-close`).
     - Clicking the close button dismisses and hides the floating widget for the active video session.
  3. Interactive Drag & Drop:
     - Listen for `mousedown`, `mousemove`, `mouseup` on the pill wrapper and menu header.
     - Move > 4px enters drag mode (`cursor: grabbing`), updating `left`/`top` clamped within the screen viewport.
     - Suppress click toggle upon drag release to prevent accidental dropdown opening.
     - Persist the user's custom offset and ratio in `sessionStorage` and `localStorage` so the button remembers its customized location across video changes and scrolling.
  4. Viewport Overflow Protection:
     - If the widget is positioned in the lower viewport half (`top > innerHeight - 420`), automatically expand the dropdown menu upwards (`.open-up`).
     - If positioned near the left edge (`left < 400`), align dropdown to flex-start (`.align-left`).
  5. Opacity & Invariants:
     - Preserve 20% idle opacity, smoothly transitioning to 100% on hover, drag, and open dropdown.
     - Keep download speed core engines untouched.

### ADR-016: Singleton Floating Download Trigger & Active Player Attachment
- **Date**: 2026-10-28
- **Status**: Accepted & Implemented
- **Context**:
  - In `extension/content.js`, `showFloatingDownloadBar` previously created a new `document.createElement('div')` and called `document.body.appendChild(bar)` on every media element detected and on every network stream detected.
  - On pages containing multiple media elements (galleries, carousels, playlists, AI video generation platforms like "Nano Banana 2.1", social feeds), or upon React virtual DOM re-renders, 10+ duplicate UDM buttons spawned simultaneously across the page in a row.
- **Decision**:
  1. Enforce a Strict Singleton Floating Trigger:
     - Only ONE floating download widget (`#udm-singleton-bar`) may exist in the entire DOM at any given moment.
     - Scan for and immediately prune any redundant `.udm-video-trigger-container` elements.
  2. Active Player Dynamic Attachment:
     - The singleton trigger attaches dynamically to the `currentTargetMedia`:
       - Triggered upon `play` on any video/audio element.
       - Triggered upon `mouseenter` on any media player container (`.html5-video-player`, `[class*="player"]`, `.video-container`).
       - If multiple media elements exist on page load, paused elements DO NOT spawn download buttons.
  3. Minimum Size & Visibility Threshold:
     - Require minimum dimensions (`rect.width >= 160 && rect.height >= 90`) to prevent attaching to tiny tracking beacons, thumbnails, or invisible background audio elements.
  4. Dismiss Handling:
     - Closing the widget hides the singleton bar and marks the active media element as dismissed.

### ADR-017: Multi-Origin Cookie Aggregation, Browser Headers, and Cloudflare Fallback Bypass
- **Date**: 2026-10-29
- **Status**: Accepted & Implemented
- **Context**:
  - Downloads from Cloudflare-protected domains (e.g. `gdc.sonniss.com` / `downloads.sonniss.com`) succeeded in the native browser after solving Turnstile, but stalled at `0.000 MB (0.00%)` with `Receiving data...` in UDM.
  - Root causes:
    1. Cross-subdomain cookie omission: `chrome.cookies.getAll({ url })` for `downloads.sonniss.com` failed to include `cf_clearance` set on `gdc.sonniss.com` or root `.sonniss.com`.
    2. Missing Referrer: `referrer-policy: same-origin` caused `downloadItem.referrer` to be empty, so no referer was passed to UDM.
    3. Missing Browser Client Hints: `curl` sent bare HTTP headers without `Sec-CH-UA`, `Sec-Fetch-*`, `Accept-Language`, triggering Cloudflare WAF bot blocks (HTTP 403).
    4. Infinite Segment Retry: `download_segment` marked 403 responses as `waiting`, entering an infinite loop with 0 KB/s without reporting an error.
    5. Premature Native Cancellation: `onDeterminingFilename` cancelled Chrome's working download without verifying UDM's ability to complete it.
- **Decision**:
  1. Multi-Origin Cookie Aggregation:
     - Implement `getComprehensiveCookies(downloadUrl, referrerUrl)` in `background.js` querying direct URL, referrer/active tab URL, and root domain.
  2. Tab Referrer Fallback:
     - If `downloadItem.referrer` is empty, fallback to active tab URL where the user completed the challenge.
  3. Browser Client Hints & Range GET Probe:
     - Send standard Chrome browser headers (`Sec-CH-UA`, `Sec-Fetch-*`, `Accept`, `Accept-Language`) in `probe_remote_file()` and `download_segment()`.
     - Automatically fallback from `HEAD` to `Range: bytes=0-0` GET if CDNs reject `HEAD` with 403/405.
  4. Fatal Error Detection & Native Browser Fallback:
     - Break worker loop on repeated HTTP 403/401 errors and mark status as `error`.
     - In `PopoutDownloader.mm`, display "Download in Browser" button upon 403/auth error, allowing 1-click native browser download.
     - In `content.js`, add `Alt` key click bypass allowing direct native browser downloads.

### ADR-018: Master Extension ON/OFF Switch & Comprehensive File Download Detection
- **Date**: 2026-10-29
- **Status**: Accepted
- **Context**:
  - The user requested an Extension ON/OFF switch on the extension popup to easily pause and resume UDM interception.
  - The user reported "not download detected":
    1. `isBypassed(url)` had an over-broad prefix match (`url.startsWith(u) || u.startsWith(url)`), which falsely bypassed all downloads from a domain if any URL from that domain had been previously bypassed.
    2. Bypass entries were not consumed upon use, persistently blocking subsequent legitimate download attempts.
    3. `popup.html` and `popup.js` only listed detected video/audio media; when users were on general download pages with software, archives (ZIP, RAR), or documents (PDF), the popup reported 0 detected files.
    4. `popup.js` had `autoCapture: false` default in `chrome.storage.local.get`, conflicting with `background.js` default `true`.
- **Decision**:
  1. Master Extension ON / OFF Switch:
     - Introduce `extensionEnabled` in `chrome.storage.local` (default: `true`).
     - Render a prominent, interactive Master Switch in `popup.html` with real-time status banner: "UDM EXTENSION: ON" vs "UDM EXTENSION: OFF".
     - When OFF, dynamically display a red `"OFF"` badge on the extension icon toolbar, ignore all download interception in `background.js`, and hide/disable on-page triggers in `content.js`.
  2. Strict Bypass Resolution & Single-Use Consumption:
     - Constrain `isBypassed` to exact URL matching (`cleanUrl(url) === cleanUrl(u)`).
     - Automatically consume and remove the bypass entry once the browser starts downloading, so future downloads of the same link can be captured by UDM.
  3. Universal Download & File Detection in Popup:
     - Scan and detect downloadable archive/software files (`.zip`, `.rar`, `.7z`, `.dmg`, `.iso`, `.pdf`, `.exe`, `.tar`, `.gz`, `.pkg`, etc.) on the current page and display them under a dedicated section in the popup with 1-click "Download with UDM" action.
  4. Synchronized Auto-Capture Defaults:
     - Standardize `autoCapture: true` default across `popup.js` and `background.js`.

### ADR-019: Fail-Safe Browser Download Interception & Elimination of DOM Click Hijacking
- **Date**: 2026-10-30
- **Status**: Accepted
- **Context**:
  - The user reported: "download not work from page i cannot able to download".
  - Root causes:
    1. DOM Click Hijacking in `content.js`: A capturing `click` listener called `e.preventDefault()` and `e.stopPropagation()` on all `<a>` tags matching file extensions. This killed native browser navigation and webpage click handlers (e.g. single-page applications, dynamic download token generators, form submissions, and Cloudflare-protected sites like Sonniss).
    2. Premature Download Cancellation in `background.js`: In `chrome.downloads.onDeterminingFilename`, the Chrome browser download was cancelled *before* verifying that UDM successfully received and accepted the download. If UDM was unresponsive or returned an error, the download was killed in both Chrome and UDM, preventing the user from downloading.
    3. Silent Dropping in `Orchestrator::prebuffer_download`: Clicking a link for a URL that was previously in the database with status `queued`, `paused`, or `error` silently returned `existing->id` without showing the confirmation dialog or starting the transfer.
- **Decision**:
  1. Remove `e.preventDefault()` on normal HTTP/HTTPS links in `content.js`: Allow browser navigation and webpage scripts to execute naturally. Let Chromium's native `chrome.downloads.onDeterminingFilename` handle interception at the download layer.
  2. Fail-Safe Download Handshake: In `background.js`, only cancel the Chrome download after `sendDownloadToApp` returns a confirmed success. If UDM is offline or fails, immediately fallback to native Chrome download via `suggest()`.
  3. Re-trigger Dialog for Existing Tasks: In `Orchestrator::prebuffer_download`, re-fire `new_download_request_cb_` for queued, paused, or errored tasks so user clicks always bring up the download dialog.
  4. "Download in Browser" Option in `DownloadConfirmationDialog`: Add a prominent "Download in Browser" button directly to the confirmation dialog for instant 1-click fallback.
  5. Automatic Cloudflare 403 Handshake Fallback: In `ExtensionBridge.cpp`, probe the remote URL during `/add-download`. If Cloudflare bot protection blocks cURL (HTTP 403/401), automatically register a bypass and return `fallback_to_browser: true`, preventing Chrome from canceling the download so the user gets a seamless native download without any manual action.
