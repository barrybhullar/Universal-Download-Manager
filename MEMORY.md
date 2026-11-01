# System Memory & Active State

## Current Focus
Phase 27 Completed (Assembling 100% Stall Resolution & Stream Auto-Completion):
1. Root Cause Analysis:
   - For in-browser stream tunnel downloads (e.g. Google Drive multi-file Takeout ZIPs), 100% of the bytes were downloaded and written uncorrupted to disk.
   - However, after all bytes were read, `extension/background.js` called `await reader.read()`. Because Google's Scotty CDN uses persistent HTTP/2 keep-alive, the server did not immediately terminate the stream or send TCP FIN.
   - `reader.read()` blocked waiting for server disconnect, so `if (done)` was never reached and explicit `eof=1` was never sent.
   - In `DownloadTask::write_stream_chunk`, completion only triggered if `is_eof` was explicitly true. Because `is_eof` never arrived, `record_.status` remained `"downloading"`.
   - In `MainWindow.mm`, when `dl.status == "downloading"` and `dl.progress >= 99.8%` (here 100.0%), the UI formatted the text as `"Assembling... (100.0%)"`.
2. Resolution:
   - In `extension/background.js`: Added check in `pipeBrowserStreamToUdm` — if `totalSize > 0 && totalPiped >= totalSize`, cancel the reader (`reader.cancel()`), send `eof=1&total=${totalPiped}`, and break out immediately without hanging.
   - In `DownloadTask::write_stream_chunk`: Added auto-completion trigger `if (is_eof || (record_.total_size > 0 && total_downloaded_.load() >= record_.total_size))`, flushing disk with `fsync()`, closing fd, and marking `status = "completed"`.
   - In `Orchestrator.cpp`: Added auto-heal in `init()` and `get_all_downloads()` to resolve tasks whose disk size matches `total_size`.
   - In `MainWindow.mm` and `PopoutDownloader.mm`: Ensured rows display `"Complete"` and play the completion chime when 100% of bytes are downloaded.
3. Verification Cascade:
   - `make test` executed and passed 5/5 test suites.
   - Packaged DMG (`make dmg`), installed to `/Applications` (`make install`), and launched UDM.
   - Verified in `udm.db`: All 4 previously stalled downloads (`CinePacks LUTS`, `71 SFX`, `71 SFX PACK`, `27 SFX`) were auto-healed and transitioned to `status = "completed"`.

## Current Milestones
- [x] Phase 1-27 complete.
- [x] Stream tunnel auto-completion & assembling stall fixed.
- [x] Verification Cascade passed (5/5 test suites).
- [x] DMG packaged, codesigned, installed to `/Applications`, and running live.
