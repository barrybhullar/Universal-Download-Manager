# Product Requirements Document (PRD)
## Universal Download Manager (UDM) — YouTube Speed, Duplicates & Folder Navigation

### 1. Overview & Problem Statement
Users reported three core issues impacting daily use:
1. **Slow YouTube & Streaming Downloads**: Speeds drop or throttle to ~50–100 KB/s on YouTube and media streams due to aggressive SABR rate-limiting on web player clients and the inclusion of `--no-cookies` which flags requests as anonymous bots.
2. **Duplicate Downloads Without Confirmation**: Attempting to download the same URL or file twice starts a redundant second download in parallel or silently overwrites the file without asking the user to Replace, Auto-Rename, or Cancel.
3. **"Open Containing Folder" and "Open File" Not Working**: Context menu actions `onOpenFileContext` and `onOpenFolderContext` were defined in the table menu but had no implementation in `MainWindowController`. `PopoutDownloader` also lacked an "Open Folder" button.

### 2. Objectives & User Stories
- **US-1 (Fast YouTube & Streaming)**: As a user, I want YouTube downloads to run at full bandwidth (10–100+ MB/s) by bypassing YouTube's web SABR throttling and utilizing multi-connection fragment downloads.
- **US-2 (Duplicate Conflict Resolution)**: As a user, when I add an existing download or target an existing file, UDM must warn me and provide options to: (1) Replace/Download Again, (2) Auto-Rename (e.g., `file (1).mp4`), (3) Reveal existing file in Finder, or (4) Cancel.
- **US-3 (Instant Folder & File Access)**: As a user, clicking "Open Containing Folder" (via context menu, toolbar, or popout dialog) must immediately reveal the file highlighted in Finder. Clicking "Open File" must launch the file in its default system viewer.

### 3. Out of Scope
- Rewriting the entire application from C++/Objective-C into Swift.
- Bypassing DRM-protected content (e.g. Widevine L1).

### 4. Acceptance Criteria
- [ ] Context menu "Open Containing Folder" and "Open File" work reliably for completed and in-progress files.
- [ ] Toolbar features an "Open Folder" button that reveals selected file or the downloads directory.
- [ ] `PopoutDownloader` includes an "Open Folder" button alongside "Open File" upon completion.
- [ ] Duplicate active download triggers a "Download already active" alert and brings existing progress popout to front.
- [ ] Duplicate completed download presents choice: Replace, Auto-Rename, Open File, or Cancel.
- [ ] Existing on-disk file conflict in `DownloadConfirmationDialog` prompts user to Replace, Auto-Rename, or Cancel.
- [ ] YouTube streaming engine uses `--extractor-args "youtube:player_client=android,web"`, `--throttled-rate 100K`, `-N 16`, and eliminates `--no-cookies`.
- [ ] Unit and audit regression tests pass 100%.
- [ ] Application bundle and DMG rebuilt and cleanly installed to `/Applications/Universal Download Manager.app`.
