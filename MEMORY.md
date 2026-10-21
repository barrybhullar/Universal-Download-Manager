# System Memory & Active State

## Current Focus
Phase 8 Completed:
1. Top Menu Bar (`NSStatusItem`): keeps UDM resident in the macOS system status bar with live aggregate download speed badge and dropdown menu.
2. Background Residence: Closing main window hides (`orderOut:nil`) without terminating; Dock icon click or Menu Bar click restores main window.
3. Auto-Open on Download: Starting a download via browser extension, Add URL, torrent, or magnet automatically unhides, activates, and brings UDM and confirmation / popout windows directly to the front.
4. Rebuilt App, DMG, and installed to `/Applications/Universal Download Manager.app`.
5. Strict Invariant: Zero modification to `src/core/DownloadTask.cpp`.

## Current Milestones
- [x] Phase 1-6 complete (YouTube acceleration, duplicate handling, Open Folder/File, 150 MB/s speed stabilization).
- [x] Phase 7 complete (Browser cancellation, file auto-pruning, hover tooltips, categorized folder & clone blueprint).
- [x] Phase 8 complete: Menu Bar Status Item & Auto-Open on Download.
- [x] Test suite 100% passed (`make test`).
- [x] DMG built (`make dmg`).
- [x] App installed and verified in `/Applications/Universal Download Manager.app` (`make install`).
