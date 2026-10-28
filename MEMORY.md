# System Memory & Active State

## Current Focus
Phase 16 Completed:
1. Singleton Floating Download Trigger & Active Player Attachment:
   - Eliminated multiple duplicate UDM floating pills spawned across rich multi-media web pages (e.g. AI tools like "Nano Banana 2.1", video generation galleries, playlists, feeds).
   - Enforced a strict Singleton architecture: exactly ONE `#udm-singleton-bar` can exist in the entire DOM. Pruned any orphaned/duplicate `.udm-video-trigger-container` nodes.
   - Attached dynamically to `currentTargetMedia`: moves to and updates formats for the actively playing or currently hovered video player (`mouseenter` on player container or `play` event).
   - Enforced minimum display dimensions (`rect.width >= 160 && rect.height >= 90`) to strictly ignore tiny tracking beacons, preview thumbnails, and invisible background audio.
   - De-duplicated sniffer and network event triggers to prevent re-instantiating floating bars.
2. Invariant: Preserved `DownloadTask.cpp` throughput bonding and worker connection pooling intact.

## Current Milestones
- [x] Phase 1-16 complete.
- [x] Test suite verification (`make test`).
- [x] Clean build & DMG rebuild (`make dmg`).
- [x] Application reinstall to `/Applications/Universal Download Manager.app` (`make install`).
- [x] Codesign verification (`codesign --verify --deep --strict "/Applications/Universal Download Manager.app"`).
