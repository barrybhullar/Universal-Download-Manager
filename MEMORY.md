# System Memory & Active State

## Current Focus
Phase 19 Completed:
1. Fail-Safe Browser Download Interception & Elimination of DOM Click Hijacking:
   - Removed `e.preventDefault()` and `e.stopPropagation()` from normal HTTP/HTTPS links in `extension/content.js`. Webpage event handlers, dynamic download tokens, and native browser requests now execute naturally.
   - Fail-Safe Download Handshake in `extension/background.js`: Only cancel the native Chrome download *after* UDM desktop app confirms successful registration. If UDM is offline or fails, Chrome natively downloads the file via `suggest()`.
   - In `Orchestrator::prebuffer_download`: Re-fire `new_download_request_cb_` when existing tasks are in status `queued`, `paused`, or `error` so user clicks always bring up the download confirmation dialog.
   - In `DownloadConfirmationDialog.mm`: Added a prominent "Download in Browser" button directly to the confirmation dialog for instant 1-click fallback.
   - In `MainWindow.mm`: Guaranteed `registerCallbacks` is called directly during `initWithOrchestrator:`.
2. Invariant: Preserved `DownloadTask.cpp` throughput bonding and worker connection pooling intact.

## Current Milestones
- [x] Phase 1-19 complete.
- [x] Verification Cascade passed (5/5 test suites).
- [x] App rebuilt, packaged to DMG, installed to `/Applications/Universal Download Manager.app`, and process restarted.
- [x] Codesign verified.
