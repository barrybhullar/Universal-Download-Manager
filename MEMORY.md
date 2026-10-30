# System Memory & Active State

## Current Focus
Phase 24 Completed:
1. Complete Categories Sidebar Redesign & Contrast Overhaul:
   - Fixed Dark Charcoal header bar bug where `catTitle.textColor = labelColor` rendered black text on dark background in Light Mode.
   - Built modern 34px macOS Sidebar Header with `sidebar.left` icon, crisp `CATEGORIES` bold title in `secondaryLabelColor` (adaptive high-contrast across Light & Dark modes), 1-click collapse/expand all button (`chevron.up.chevron.down`), and a subtle bottom hairline divider.
   - Replaced plain table background with native macOS `NSVisualEffectView` (`NSVisualEffectMaterialSidebar`) and a subtle 1px vertical hairline divider separating the sidebar from the download list.
   - Fixed tree alignment hierarchy in `setupTreeData`: removed false `isParent = YES` flags on childless items (`Unfinished`, `Finished`, `Grabber projects`, `Queues`) so that all top-level root items align in a clean vertical line (`x = 24`), and child categories (`Compressed`, `Documents`, `Audio`, `Programs`, `Video`, `Torrents`) are neatly indented at `x = 38`.
   - Replaced legacy `+` / `−` square button with modern SF Symbol chevrons (`chevron.down` / `chevron.right`). Added double-click to expand/collapse.
   - Implemented `SidebarRowView` (`NSTableRowView`) with rounded pill selection highlight (`cornerRadius = 6`) using macOS accent color.
   - Implemented `SidebarCellView` (`NSTableCellView`) with dynamic contrast switching: when selected, titles, pill badges, chevrons, and icons shift to crisp white; when unselected, titles use `labelColor`, badges use subtle pill background with `secondaryLabelColor`, and icons use vibrant palette tints.
   - Sized comfortable row height to 28px and sidebar width to 230px, preventing label truncation ("Grabber projects").
   - Renamed top toolbar button label from `"Open Torrent"` to `"Torrent"` to prevent `"Open Torr..."` truncation.
2. Verification Cascade passed (5/5 unit & audit suites). App packaged, codesigned, installed, and launched.

## Current Milestones
- [x] Phase 1-24 complete.
- [x] Verification Cascade passed (5/5 test suites).
- [x] App rebuilt, packaged, codesigned, installed, and restarted.
