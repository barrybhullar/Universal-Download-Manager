# System Memory & Active State

## Current Focus
Phase 11 Completed:
1. Browser "This page wants to save" Save As Dialog Suppressed:
   - Synchronous `return true` implemented in `onDeterminingFilename` to satisfy Chromium's async contract.
   - `suggest({ filename: downloadItem.filename })` called immediately after `chrome.downloads.cancel(...)` to cleanly fulfill and finalize Chrome's filename determination state machine without triggering the native save prompt.
2. Real Filename Resolution (.mkv vs .bin):
   - Eliminated premature `onCreated` dispatch to UDM before headers were negotiated.
   - Handled filename determination exclusively in `onDeterminingFilename`, capturing the true server-negotiated filename (`Kattalan.2026.2160p.4K.MMAX.WEB.mkv`).
3. Intelligent Debounce Override:
   - When a request with a genuine file extension (`.mkv`, `.mp4`, etc.) arrives, it overrides any prior generic fallback `.bin` request instead of being dropped by debounce.
4. Native `Content-Disposition` Detection in `DownloadTask.cpp`:
   - Added RFC 5987 / RFC 6266 `filename*=` and standard `filename=` parsing in HTTP probe headers.
   - If an active download starts with a fallback name (`download_*.bin`), probe extracts the real filename and renames the file buffer and updates category folder without dropping speed.
5. Reactive UI Sync in `DownloadConfirmationDialog.mm`:
   - `pollTaskStatus` detects filename upgrades dynamically, updating the dialog's filename field, category dropdown (e.g., to "Video"), and destination folder in real-time.
6. Rebuilt App, DMG, and installed to `/Applications/Universal Download Manager.app`.
7. Strict Invariant: Download speed engine preserved untouched.

## Current Milestones
- [x] Phase 1-11 complete.
- [x] Test suite 100% passed (`make test`).
- [x] Clean build & DMG rebuilt (`make dmg`).
- [x] Application reinstalled to `/Applications/Universal Download Manager.app` (`make install`).
- [x] Codesign verified (`codesign --verify --deep --strict "/Applications/Universal Download Manager.app"`).
