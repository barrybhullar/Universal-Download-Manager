# System Memory & Active State

## Current Focus
Phase 14 Completed:
1. Authenticated Web Document Filename Resolution (Google Sheets/Docs, Cookies & Async Probing):
   - Added `"cookies"` permission to `extension/manifest.json`.
   - In `extension/background.js`:
     - Added `parseContentDispositionFilename()` with RFC 5987 / RFC 6266 encoding support.
     - Captured `Content-Disposition`, `Content-Type`, and `Content-Length` for all HTTP response types in `capturedHeaderMap`.
     - In `onDeterminingFilename`: extracted `downloadItem.filename`, checked `capturedHeaderMap`, and extracted `format=` query param with tab title fallback.
     - Queried session cookies via `chrome.cookies.getAll({ url })` and forwarded `cookies`, `userAgent`, and `referer` to UDM via `/add-download`.
   - In `ExtensionBridge.cpp`: parsed `cookies`, `userAgent`, `referer` and forwarded them to orchestrator.
   - In `Orchestrator.cpp`: extracted format/export/type from URLs, generating `Document_<ts>.<ext>` into `Documents` folder instead of `.bin` in `Programs`. Forwarded cookies, user_agent, referer to `DownloadTask`.
   - In `DownloadTask.hpp` & `DownloadTask.cpp`: stored cookies, user_agent, referer; added `async_probe()` that runs immediately on task prebuffering with session cookies, populating exact file size and `Content-Disposition` filename before the user starts the download; applied cookies and headers to segment downloads.
   - In `DownloadConfirmationDialog.mm`: dynamically updated filename, category, destination folder, and exact file size in real-time when `async_probe` completes.
2. Invariant: Preserved `DownloadTask.cpp` throughput bonding and worker connection pooling intact.

## Current Milestones
- [x] Phase 1-14 complete.
- [x] Test suite verification (`make test`).
- [x] Clean build & DMG rebuild (`make dmg`).
- [x] Application reinstall to `/Applications/Universal Download Manager.app` (`make install`).
- [x] Codesign verification (`codesign --verify --deep --strict "/Applications/Universal Download Manager.app"`).
