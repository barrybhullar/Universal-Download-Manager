# Design System & UX Specification — Universal Download Manager (UDM)

## 1. Platform & Visual Language
UDM combines a native **macOS AppKit/Cocoa** desktop application (`lsMinimumSystemVersion` 14.0+) with a **Manifest V3 Chrome Extension** (`extension/`).

### macOS Native Desktop App (`src/ui/`)
- **Typography:** Native macOS system font (`SF Pro` via `NSFont systemFontOfSize` / `boldSystemFontOfSize`), monospaced tabular figures for speeds, sizes, and ETAs.
- **Colors:** System semantic colors (`NSColor controlBackgroundColor`, `textColor`, `secondaryLabelColor`, `systemBlueColor`, `systemGreenColor`, `systemRedColor`) supporting both macOS Light and Dark appearances automatically.
- **Window Geometries:**
  - `MainWindow` (`src/ui/MainWindow.mm`): `1260 × 680` default frame, sidebar category tree (`All Downloads`, `Compressed`, `Documents`, `Audio`, `Programs`, `Video`, `Torrents`) + toolbar with hover tooltips + live status bar (`NSStatusItem`). Closing hides (`orderOut:nil`) rather than quitting.
  - `DownloadConfirmationDialog` (`src/ui/DownloadConfirmationDialog.mm`): `620 × 260` modal/panel with URL, filename, category selector (`Video`, `Audio`, `Compressed`, `Documents`, `Programs`, `General`), destination path, and deferred `Start Download` / `Cancel` actions.
  - `PreferencesWindow` (`src/ui/PreferencesWindow.mm`): `640 × 530` 6-tab preferences window with aligned form controls.
  - `PopoutDownloader` (`src/ui/PopoutDownloader.mm`): Compact live-progress popout featuring speed graph/progress bar, `Pause/Resume`, `Cancel`, `Open File`, and `Open Folder`.

### Chrome Extension (`extension/popup.html`, `extension/content.js`)
- **Popup:** Clean card-based layout aggregating detected media into **one unified card per video**; expanding reveals format rows (`4320p 8K UHD`, `2160p 4K UHD`, `1440p 2K QHD`, `1080p`, `720p`, `480p`, `360p`, `WAV`, `MP3`) with quality badges.
- **In-Page Video Trigger:** Floating download trigger positioned at the top-right corner of HTML5 `<video>` players at `20%` opacity, transitioning smoothly to `100%` opacity on hover.

## 2. UX States & Interaction Rules
- **Loading / Probing:** `DownloadConfirmationDialog` displays live reactive metadata (`Content-Type`, `Content-Disposition` filename, file size) as the C++ `DownloadTask` probe completes.
- **Conflict States:** Duplicate active downloads bring the existing `PopoutDownloader` to front; completed/on-disk conflicts prompt `Replace`, `Auto-Rename` (`file (1).ext`), `Reveal in Finder`, or `Cancel`.
- **Empty / Missing File States:** Deleted files on disk are automatically pruned from the download table; missing-file actions fail gracefully without crashing.
- **Non-Blocking Cancellation:** Cancelling an active download detaches thread cleanup asynchronously so the macOS Cocoa main thread never stalls or beachballs.
