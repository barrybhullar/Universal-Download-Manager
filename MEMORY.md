# System Memory & Active State

## Current Focus
Phase 9 Completed:
1. Software Settings Menu Alignment: Pixel-perfect redesign of `PreferencesWindow.mm` with standard macOS geometry, uniform margins, aligned labels/controls, and expanded window size (`640x530`).
2. Floating Video Trigger: Placed at the top-right corner of the video player, resting at 20% opacity (`opacity: 0.20`), transitioning to 100% on hover (`:hover`) or open.
3. Multi-Format Support on Click: Displaying full list of formats up to 8K UHD (4320p), 4K UHD (2160p), 2K QHD (1440p), 1080p, 720p, 480p, 360p, Wave Lossless Audio (.wav), and MP3 (320 kbps).
4. Rebuilt App, DMG, and installed to `/Applications/Universal Download Manager.app`.
5. Strict Invariant: Preserve download speed engine.

## Current Milestones
- [x] Phase 1-8 complete.
- [x] Phase 9 complete: Settings UI Alignment, Top-Corner Video Trigger (20% Opacity) & 8K/WAV/MP3 Formats.
- [x] Test suite 100% passed (`make test`).
- [x] Clean build & DMG rebuilt (`make dmg`).
- [x] Application reinstalled to `/Applications/Universal Download Manager.app` (`make install`).
