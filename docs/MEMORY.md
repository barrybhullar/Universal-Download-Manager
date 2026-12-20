# System Memory & Active State

## Current Focus
Phase 29 Completed (Vibe Coding Docs Unification, ExtensionBridge Security Hardening, Build Hygiene & v2.1.1 Release):
1. Documentation & Vibe Coding Compliance:
   - Consolidated all canonical Vibe Coding docs (`PRD.md`, `ARCHITECTURE.md`, `DECISIONS.md`, `MEMORY.md`, `TASKS.md`, `RULES.md`, `SECURITY.md`, `TEST_PLAN.md`) into `docs/`.
   - Created `docs/DESIGN.md` documenting macOS AppKit window geometries, typography/colors, Chrome Extension popup/overlay UI, and UX states.
   - Verified and checked off the 3 remaining completed Acceptance Criteria in `docs/PRD.md`.
2. Security Hardening (`src/net/ExtensionBridge.cpp` & `src/net/ExtensionBridge.hpp`):
   - Replaced wildcard `Access-Control-Allow-Origin: *` with strict `is_allowed_origin()` allowlist (`chrome-extension://`, `moz-extension://`, `http://127.0.0.1`, `http://localhost`), returning `403 Forbidden` for disallowed browser origins.
   - Enforced `is_allowed_url_scheme()` (`http://`, `https://`, `magnet:`) on `/add-download`, `/downloads`, `/add-torrent`, and `/bypass-url`.
   - Implemented `sanitize_destination_dir()` using `std::filesystem::weakly_canonical` to block `..` traversal, relative paths, and protected system directories (`/System`, `/Library`, `/usr`, `/bin`, `/sbin`, `/etc`, `/private/etc`, `/var/root`).
   - Added `try/catch` around `std::stoll` on `/stream-chunk` `total` query parameter and updated `/health` version to `2.1.1`.
3. Build Hygiene & Expanded Testing (`Makefile`, `tests/test_audit_suite.cpp`):
   - Moved object/dependency files from `src/` into `build/obj/` and synced `CFBundleShortVersionString` to `2.1.1`.
   - Added Section 6 (`test_extension_bridge_security`) to `tests/test_audit_suite.cpp` and added `extension/manifest.json` + `node --check` JS syntax validation to `make test`.
4. Verification Cascade:
   - `make clean && make test` passed (Unit Tests, 6/6 Audit & Security Tests, Extension Manifest & JS checks).
   - `make dmg && make install` packaged `build/UniversalDownloaderManager.dmg` and installed `Universal Download Manager.app` v2.1.1 to `/Applications`.

## Current Milestones
- [x] Phase 1-29 complete.
- [x] Native Messaging Host (`udm_native_host`) + auto-launch from Chrome/Brave/Edge extension implemented and verified.
- [x] Custom macOS menu bar icon (U + download arrow template `NSImage`) implemented.
- [x] Documented Windows PC port & zero-server auto-update architecture in `docs/WINDOWS_PORT.md`.
- [x] ToffeeShare & WebRTC StreamSaver virtual stream bypass implemented.
- [x] UI freeze eliminated with asynchronous thread detachment in `cancel()`.
- [x] Content-Type validation added to prevent saving HTML error pages as binary files.
- [x] Verification Cascade passed (5/5 test suites).
- [x] DMG packaged, codesigned, installed to `/Applications`, and running live.
