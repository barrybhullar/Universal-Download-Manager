# System Memory & Active State

## Current Focus
Phase 23 Completed:
1. Native macOS .torrent File Association & In-App Torrent Opening:
   - Updated `Makefile` with `CFBundleDocumentTypes` for `.torrent` (`application/x-bittorrent`, role `Editor`) and `CFBundleURLTypes` for `magnet:` links.
   - Implemented `application:openFile:`, `application:openFiles:`, and `application:openURLs:` in `AppDelegate` (`src/main.mm`) to automatically dispatch `.torrent` files and magnet URLs directly to `Orchestrator::start_torrent()`.
   - Added `Open Torrent` button on Top Toolbar (`arrow.down.doc.fill`), `File -> Open .torrent File...` (Cmd+O) in Menu Bar and Tray Menu.
   - Added full Drag & Drop support to the main window (`NSDraggingDestination` for `.torrent` file URLs).
   - Added "Browse .torrent..." button to the "Add Download URL" modal dialog.
2. Auto-Start Downloads Toggle (Silent Mode):
   - Added persistent setting `auto_start_downloads` in SQLite `Database.hpp` / `Database.cpp` (`AppSettings`).
   - Integrated into `Orchestrator::prebuffer_download()`: when enabled, downloads immediately start/commit without triggering `DownloadConfirmationDialog`.
   - Added 1-click `⚡ Auto: ON` / `⚡ Auto: OFF` toggle button on the Main Window Toolbar (`bolt.circle.fill`), `File -> Auto-Start Downloads (Silent Mode)` menu item, Tray menu item, and checkbox in `PreferencesWindow -> General`.
3. Verification Cascade passed (5/5 unit & audit suites). App packaged, codesigned, installed, and launched.

## Current Milestones
- [x] Phase 1-23 complete.
- [x] Verification Cascade passed (5/5 test suites).
- [x] App rebuilt, packaged, codesigned, installed, and restarted.
