# System Memory & Active State

## Current Focus
Implementing the 3 user-requested features:
1. High-Speed YouTube & Streaming downloads (bypassing SABR rate-limits, parallel fragment streams).
2. Duplicate detection and conflict resolution dialog (Replace, Auto-Rename, Open File, Cancel).
3. "Open Folder" and "Open File" fixes across context menu, toolbar, and popout window.

## Current Milestones
- [x] Context & Architecture documents created (`PRD.md`, `ARCHITECTURE.md`, `TASKS.md`, `DECISIONS.md`, `MEMORY.md`).
- [x] Phase 2: Open Folder & Open File implementation (context menu, toolbar button, popout button).
- [x] Phase 3: Duplicate conflict resolution (prevent active duplicates, prompt for completed files, auto-rename on disk collision).
- [x] Phase 4: High-speed YouTube streaming optimization (android player client, 100K throttled-rate reconnect, 16 fragments, cookie support).
- [x] Phase 5: Verification cascade, DMG creation, and application replacement in `/Applications`.
