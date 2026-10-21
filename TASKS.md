# Task List: YouTube Speed, Duplicate Conflict Resolution & Folder Navigation

## Phase 1: Context & Specification Documents
- [x] Create `PRD.md` defining requirements and acceptance criteria
- [x] Create `ARCHITECTURE.md` documenting system components
- [x] Create `TASKS.md` with phased execution plan
- [x] Create `MEMORY.md` and `DECISIONS.md`

## Phase 2: Open Folder & Open File Implementation
- [x] Implement `onOpenFolderContext` in `MainWindow.mm` to reveal selected file in Finder via `[[NSWorkspace sharedWorkspace] selectFile:inFileViewerRootedAtPath:]`
- [x] Implement `onOpenFileContext` in `MainWindow.mm` to launch selected file via `openURL`
- [x] Add "Open Folder" button on `MainWindow` toolbar (`onOpenFolderClicked`)
- [x] Add "Open Folder" button on `PopoutDownloader.mm` when download is completed

## Phase 3: Duplicate Download Prevention & Resolution System
- [x] Add `find_download_by_url()` and `find_download_by_path()` in `Database`
- [x] Add duplicate callback in `Orchestrator` (`register_duplicate_download_callback`)
- [x] Prevent duplicate simultaneous downloading in `prebuffer_download()`
- [x] Show user alert in `MainWindow` for duplicate downloads:
  * If active: notify and bring existing popout to front
  * If completed: offer Replace, Auto-Rename, Open File, or Cancel
- [x] Add on-disk collision detection in `DownloadConfirmationDialog -onStartClicked`:
  * If file already exists: prompt user for Overwrite / Replace, Auto-Rename (`filename (1).ext`), or Cancel
  * Add automatic unique filename helper `generate_unique_filename()`

## Phase 4: High-Speed YouTube & Video Streaming Engine Optimization
- [x] In `DownloadTask.cpp`:
  * Remove `--no-cookies` argument
  * Add `--extractor-args "youtube:player_client=android,web"` to bypass SABR throttling
  * Add `--throttled-rate 100K` to auto-reconnect dropped connections
  * Set `-N 16` concurrent fragments and high-throughput buffer
  * Use `--cookies-from-browser` if configured in settings
- [x] In `PreferencesWindow.mm`:
  * Add browser cookie selection dropdown for YouTube & Streaming sites
- [x] In `extension/popup.js`:
  * Ensure `pageUrl` is correctly forwarded to `sendToApp`

## Phase 5: Testing & Verification Cascade
- [x] Add test cases to `tests/test_audit_suite.cpp` covering duplicate detection, filename deduplication, and streaming arguments
- [x] Run full test suite (`make test`)
- [x] Run clean build (`make clean && make all`)
- [x] Build DMG (`make dmg`)
- [x] Reinstall to `/Applications/Universal Download Manager.app` (`make install`)
- [x] Verify live binary launch and codesign

## Phase 6: Full-Speed Stability, Persistent TCP Connections & SQLite Transaction Batching
- [x] In `src/storage/Database.cpp`:
  * Wrap `save_segments` in `BEGIN IMMEDIATE TRANSACTION` and `COMMIT TRANSACTION` to eliminate autocommit disk latency.
- [x] In `src/core/DownloadTask.cpp`:
  * Pin each worker thread permanently to its adapter (`adapters_[w % adapters_.size()].name`).
  * Remove `split_largest_segment` aggressive truncation so active connections aren't aborted mid-stream.
  * Only reset curl handles on transport errors (`CURLE_COULDNT_CONNECT`, `CURLE_OPERATION_TIMEDOUT`, `CURLE_RECV_ERROR`), not on normal range completions (`CURLE_OK` or expected chunk boundary).
  * Share open file descriptor across workers during download; perform final sync only at 100% completion.
  * Asynchronously debounce segment persistence to monitoring loop.
  * Implement rolling window speed calculation for stable, non-fluctuating speed reporting.
- [x] Verification Cascade:
  * Run test suite (`make test`)
  * Run clean build (`make clean && make all`)
  * Build DMG (`make dmg`)
  * Replace `/Applications/Universal Download Manager.app` (`make install`)
  * Codesign verification and user reminder.
