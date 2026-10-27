# System Memory & Active State

## Current Focus
Phase 15 Completed:
1. Draggable On-Video Download Widget, Side Positioning & Movable Close Button:
   - Relocated default anchor from video top (`rect.top + 12`) to the right side (middle-lower side at ~55% height), strictly keeping it clear of video titles, headers, and playback controls.
   - Restructured the floating pill into a cohesive unit (`.udm-pill-wrapper`) containing a grip handle, the download button (`.udm-icon-pill`), and an attached dismiss close button (`.udm-pill-close`), ensuring both the button and close button move together.
   - Added smooth click-and-hold drag-and-drop (`mousedown`, `mousemove`, `mouseup`) with threshold detection (> 4px) to suppress click toggle during dragging and retain fast click-to-open responsiveness.
   - Added automatic overflow protection (`.open-up`, `.align-left`) so dropdown format lists never clip beyond screen boundaries.
   - Persisted user dragged position across scrolling and video changes.
   - Preserved 20% idle opacity, transitioning to 100% on hover, drag, and open dropdown.
2. Invariant: Preserved `DownloadTask.cpp` throughput bonding and worker connection pooling intact.

## Current Milestones
- [x] Phase 1-15 complete.
- [x] Test suite verification (`make test`).
- [x] Clean build & DMG rebuild (`make dmg`).
- [x] Application reinstall to `/Applications/Universal Download Manager.app` (`make install`).
- [x] Codesign verification (`codesign --verify --deep --strict "/Applications/Universal Download Manager.app"`).
