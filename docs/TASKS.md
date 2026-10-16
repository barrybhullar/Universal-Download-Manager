# TurboBond Tasks Checklist

- [x] Remove all mentions of "C++" from the UI, titles, headers, database path, and bridge metadata.
- [x] Clean up conflicting apps, background processes, and obsolete directories.
- [x] Implement IDM Vibrant Green (`#22c55e`) progress bar in table cells and popout view.
- [x] Implement exact IDM toolbar buttons (`Add URL`, `Resume`, `Stop`, `Stop All`, `Delete`, `Delete C...`, `Options`, `Scheduler`, `Start Qu...`, `Stop Qu...`, `Grabber`, `Search downloads...`) with sizeToFit and no text truncation.
- [x] Implement collapsible categories left sidebar (`NSSplitView`) with `✕` close/hide button and `View -> Toggle Categories Sidebar` menu.
- [x] Implement collapsible hierarchical category tree (`[+]` / `[-]`) for `All Downloads` (with children: `Compressed`, `Documents`, `Music`, `Programs`, `Video`), `Unfinished`, `Finished`, `Grabber projects`, `Queues`.
- [x] Implement exact IDM main table columns: `File Name`, `Size`, `Status`, `Time Left` (ETA), `Transfer Rate` (Speed), `Last Try Date`.
- [x] Implement IDM 4-panel bottom status bar (`Total files`, `Active downloading`, `Total speed`, `Bonded interfaces`).
- [x] Redesign Preferences dialog with 4 IDM-style tabs: `General`, `Connection & Bonding`, `Save To`, `Downloads`.
- [x] Implement IDM Download Status Popout with 3 tabs (`Download status`, `Speed Limiter`, `Options on completion`), URL, Status (`Receiving data...`), Size, Downloaded, Transfer rate, Time left, Resume capability.
- [x] Implement `Show details >>` / `<< Hide details` animated collapsible popout toggle.
- [x] Implement IDM Segmented Connection Bar with red vertical tick marks for stream starting positions.
- [x] Implement Connection Streams Table with columns `N.`, `Downloaded`, and `Info` (`Receiving data... (en0/en7)`).
- [x] Synchronize Browser Extension with outside-video top-right IDM button and native dropdown format list matching Screenshot 5 (`Download all`, `1. ... 1080p`, `2. ... 720p`, `3. ... 540p`, `4. ... 360p`).
- [x] Test end-to-end download flow and verify build with 0 errors.
