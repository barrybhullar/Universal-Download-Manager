# System Memory & Active State

## Current Focus
Phase 18 Completed:
1. Master Extension ON / OFF Switch:
   - Provided user with a top-level ON/OFF master toggle directly on the extension popup (`extension/popup.html` and `extension/popup.js`).
   - When OFF: extension is completely disabled, toolbar badge shows red "OFF", zero interception, all downloads go to Chrome natively, and floating on-page video buttons are hidden.
   - When ON: extension operates normally with multi-WAN acceleration, video format detection, and automated capture.
2. Fix "Not download detected":
   - Cleaned up `isBypassed` in `background.js`: replaced over-broad prefix matching with exact URL comparison, and consumed (deleted) the bypass entry upon first use so subsequent download attempts are captured.
   - Synchronized `autoCapture: true` default in `popup.js`.
   - Added full downloadable file detection in `popup.html` and `popup.js` scanning `.zip`, `.rar`, `.7z`, `.dmg`, `.iso`, `.pdf`, `.exe`, etc. on the active tab so non-streaming downloads are visible and downloadable with 1 click.
3. Invariant: Preserved `DownloadTask.cpp` throughput bonding and worker connection pooling intact.

## Current Milestones
- [x] Phase 1-18 complete.
- [x] Test suite verification (`make test` - 5/5 passed).
- [x] Clean build & DMG rebuild (`make dmg`).
- [x] Application reinstall to `/Applications/Universal Download Manager.app` (`make install`).
- [x] Codesign verification (`codesign --verify --deep --strict "/Applications/Universal Download Manager.app"`).
