# System Memory & Active State

## Current Focus
Phase 28 Completed (ToffeeShare / WebRTC StreamSaver Bypass & UI Thread Unfreeze):
1. Root Cause Analysis:
   - ToffeeShare (and similar peer-to-peer web services like Snapdrop, ShareDrop) does not host files on a remote HTTP server. Files are streamed directly browser-to-browser over WebRTC DataChannels using `StreamSaver.js` (a virtual loopback route via ServiceWorker: `https://web.toffeeshare.com/StreamSaver/...`).
   - When UDM extension intercepted this URL, it cancelled Chrome's native download, which immediately severed the active WebRTC stream in the ToffeeShare web page.
   - When external cURL requested the URL, ToffeeShare's web server returned its single-page application HTML document (`text/html`, 11,690 bytes) instead of the actual media file (`Mandir.wav`).
   - Software Freeze Root Cause: In `DownloadTask::cancel()`, calling `monitor_thread_.join()` from the Cocoa UI main thread (e.g. from UI poll timers or user click) blocked the macOS event loop whenever worker threads were executing or joining cURL socket operations, triggering the beachball cursor / application freeze.
2. Resolution:
   - In `extension/background.js`: Added `isBrowserVirtualStream(url)` helper to detect in-browser virtual routes (`/StreamSaver/`, `streamsaver`, `toffeeshare.com`, `snapdrop.net`, `sharedrop.io`, `wormhole.app`, `blob:`, `data:`, `filesystem:`). The extension now lets the browser download these natively without cancelling the WebRTC connection.
   - In `extension/manifest.json`: Bumped version to `2.1.1`.
   - In `DownloadTask::cancel()`: Transferred `monitor_thread_` joining to a detached asynchronous cleanup thread so UI threads never stall or block.
   - In `DownloadTask.cpp`: Added `Content-Type` verification in `probe_header_cb` and `probe_remote_file()` so that if a binary file receives `text/html` without a Content-Disposition attachment, it is recognized as a web landing page and rejected cleanly.
   - In `Orchestrator::get_all_downloads()`: Cleaned up `tasks_.erase(it)` on auto-heal so tasks are not re-cancelled on every 250ms UI poll cycle.
   - Cleaned up corrupt 11KB HTML file from database and disk.
3. Verification Cascade:
   - `make test` executed and passed 5/5 test suites.
   - Packaged DMG (`make dmg`), installed to `/Applications` (`make install`), and launched UDM.
   - Verified `/health` endpoint responsive.

## Current Milestones
- [x] Phase 1-28 complete.
- [x] ToffeeShare & WebRTC StreamSaver virtual stream bypass implemented.
- [x] UI freeze eliminated with asynchronous thread detachment in `cancel()`.
- [x] Content-Type validation added to prevent saving HTML error pages as binary files.
- [x] Verification Cascade passed (5/5 test suites).
- [x] DMG packaged, codesigned, installed to `/Applications`, and running live.
