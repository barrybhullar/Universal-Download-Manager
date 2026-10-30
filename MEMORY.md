# System Memory & Active State

## Current Focus
Phase 21 Completed:
1. Resolved 0% Download Stall for Cloudflare-Protected Links (`downloads.sonniss.com`):
   - In `src/core/DownloadTask.cpp`: Added `&& !is_probing_` check in `probe_remote_file()` so that active probes from the Extension Bridge never bypass network validation even if filename & size are pre-known.
   - Fast Auth Error Transition: Immediate transition to `error` on 0-byte download when HTTP 403 / 401 is received from Cloudflare.
   - In `src/ui/PopoutDownloader.mm`: Made the prominent "Download in Browser" button visible whenever 0 bytes have been downloaded or when in error/paused state. Clicking it automatically opens the URL in the browser, adds it to bypass list, and cleans up the stalled task.
   - Installed updated binary to `/Applications/Universal Download Manager.app` and restarted the running application.
2. Invariant: Preserved `DownloadTask.cpp` throughput bonding and worker connection pooling intact.

## Current Milestones
- [x] Phase 1-21 complete.
- [x] Verification Cascade passed (5/5 test suites).
- [x] App rebuilt, packaged, codesigned, installed, and restarted.
