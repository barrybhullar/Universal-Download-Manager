# System Memory & Active State

## Current Focus
Phase 17 Completed:
1. Multi-Origin Cookie Aggregation & Cloudflare Fallback Bypass:
   - Added `getComprehensiveCookies(downloadUrl, referrerUrl)` in `extension/background.js` querying direct URL, referrer origin, and parent root domain (`.sonniss.com`) to capture `cf_clearance`, `_cfuvid`, and session cookies.
   - Added active tab URL fallback for `effectiveReferrer` when `downloadItem.referrer` is empty due to `referrer-policy: same-origin`.
   - Injected standard modern browser headers (`Sec-CH-UA`, `Sec-Fetch-*`, `Accept`, `Accept-Language`, `Upgrade-Insecure-Requests`, `User-Agent`) into all `probe_remote_file()` and `download_segment()` requests in `src/core/DownloadTask.cpp`.
   - In `probe_remote_file()`, added automatic fallback from `HEAD` to `Range: bytes=0-0` GET if CDNs/Cloudflare return 403 or 405.
   - Eliminated infinite worker retry loop upon fatal HTTP 403/401 errors, terminating cleanly with status `"error"` and explicit message.
   - Added "Download in Browser" button in `PopoutDownloader.mm` and context menu in `MainWindow.mm`, paired with `/bypass-url` in `ExtensionBridge.cpp` and `Alt` key bypass in `extension/content.js`.
2. Invariant: Preserved `DownloadTask.cpp` throughput bonding and worker connection pooling intact.

## Current Milestones
- [x] Phase 1-17 complete.
- [x] Test suite verification (`make test` - 5/5 passed).
- [x] Clean build & DMG rebuild (`make dmg`).
- [x] Application reinstall to `/Applications/Universal Download Manager.app` (`make install`).
- [x] Codesign verification (`codesign --verify --deep --strict "/Applications/Universal Download Manager.app"`).
