# System Memory & Active State

## Current Focus
Phase 13 Completed:
1. Browser Restart Historical Download Suppression:
   - Added `const sessionStartTime = Date.now();` in `extension/background.js`.
   - Persisted `cancelledDownloadIds` in `chrome.storage.local` across browser and extension restarts.
   - Filtered out historical / restored downloads (`itemStartTime < sessionStartTime - 3000ms` or older than 15s), non-in-progress downloads (`state !== 'in_progress'`), and errored/cancelled downloads in `shouldCaptureDownload`, `onDeterminingFilename`, and `onCreated`.
2. Confirmation Dialog Debouncing & Deduplication:
   - In `MainWindow.mm`, tracked dialogs via `_activeConfirmations` dictionary.
   - If a dialog is already visible for a download ID or URL, brought the existing window to front instead of tiling duplicate stacked windows.
   - In `Orchestrator.cpp`, checked database records for existing tasks by URL regardless of on-disk presence to avoid spurious re-creation.
3. Strict Invariant: Download speed engine preserved untouched.

## Current Milestones
- [x] Phase 1-13 complete.
- [x] Test suite 100% passed (`make test`).
- [x] Clean build & DMG rebuilt (`make dmg`).
- [x] Application reinstalled to `/Applications/Universal Download Manager.app` (`make install`).
- [x] Codesign verified (`codesign --verify --deep --strict "/Applications/Universal Download Manager.app"`).
