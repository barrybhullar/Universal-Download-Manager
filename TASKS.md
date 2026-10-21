# Task List: YouTube Speed, Duplicate Conflict Resolution & Folder Navigation

## Phase 1: Context & Specification Documents
- [x] Create `PRD.md` defining requirements and acceptance criteria
- [x] Create `ARCHITECTURE.md` documenting system components
- [x] Create `TASKS.md` with phased execution plan
- [x] Create `MEMORY.md` and `DECISIONS.md`

## Phase 2: Open Folder & Open File Implementation
- [ ] Implement `onOpenFolderContext` in `MainWindow.mm` to reveal selected file in Finder via `[[NSWorkspace sharedWorkspace] selectFile:inFileViewerRootedAtPath:]`
- [ ] Implement `onOpenFileContext` in `MainWindow.mm` to launch selected file via `openURL`
- [ ] Add "Open Folder" button on `MainWindow` toolbar (`onOpenFolderClicked`)
- [ ] Add "Open Folder" button on `PopoutDownloader.mm` when download is completed

## Phase 3: Duplicate Download Prevention & Resolution System
- [ ] Add `find_download_by_url()` and `find_download_by_path()` in `Database`
- [ ] Add duplicate callback in `Orchestrator` (`register_duplicate_download_callback`)
- [ ] Prevent duplicate simultaneous downloading in `prebuffer_download()`
- [ ] Show user alert in `MainWindow` for duplicate downloads:
  * If active: notify and bring existing popout to front
  * If completed: offer Replace, Auto-Rename, Open File, or Cancel
- [ ] Add on-disk collision detection in `DownloadConfirmationDialog -onStartClicked`:
  * If file already exists: prompt user for Overwrite / Replace, Auto-Rename (`filename (1).ext`), or Cancel
  * Add automatic unique filename helper `generate_unique_filename()`

## Phase 4: High-Speed YouTube & Video Streaming Engine Optimization
- [ ] In `DownloadTask.cpp`:
  * Remove `--no-cookies` argument
  * Add `--extractor-args "youtube:player_client=android,web"` to bypass SABR throttling
  * Add `--throttled-rate 100K` to auto-reconnect dropped connections
  * Set `-N 16` concurrent fragments and high-throughput buffer
  * Use `--cookies-from-browser` if configured in settings
- [ ] In `PreferencesWindow.mm`:
  * Add browser cookie selection dropdown for YouTube & Streaming sites
- [ ] In `extension/popup.js`:
  * Ensure `pageUrl` is correctly forwarded to `sendToApp`

## Phase 5: Testing & Verification Cascade
- [ ] Add test cases to `tests/test_audit_suite.cpp` covering duplicate detection, filename deduplication, and streaming arguments
- [ ] Run full test suite (`make test`)
- [ ] Run clean build (`make clean && make all`)
- [ ] Build DMG (`make dmg`)
- [ ] Reinstall to `/Applications/Universal Download Manager.app` (`make install`)
- [ ] Verify live binary launch and codesign
