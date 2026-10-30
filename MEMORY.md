# System Memory & Active State

## Current Focus
Phase 25 Completed:
1. Google Drive & Protected Host Download Stall Resolution:
   - Root Cause 1 (Cookie Header Size Blowout / Overwriting): In `extension/background.js`, `getComprehensiveCookies()` ran a wide `chrome.cookies.getAll({})` for `rootDomain = "google.com"`, pulling hundreds of unrelated cookies across Maps, Search, Mail, and YouTube. This created a 15–30 KB `Cookie:` header (violating Google's 8 KB request limit, returning HTTP 400) and allowed generic cookies to overwrite Google Drive's critical `OSID` / `SID` session cookies in the map.
   - Fix 1: Refactored `getComprehensiveCookies()` to strictly query: (1) exact download URL, (2) referrer URL, (3) host domain, (4) immediate parent domain, and (5) root domain. Added a mega-domain blacklist (`google.com`, `googleusercontent.com`, `youtube.com`, `microsoft.com`, `apple.com`, `amazon.com`) to prevent unconstrained cookie scans, and capped cookie headers to a safe 4,000 bytes.
   - Root Cause 2 (Missing SQLite Persistence for Credentials): `DownloadRecord` and `udm.db` lacked `cookies`, `user_agent`, and `referer` columns. Any task restart or app reboot wiped credentials, leaving resumed downloads unauthenticated.
   - Fix 2: Added `cookies`, `user_agent`, `referer` fields to `DownloadRecord` and added auto-migration (`ALTER TABLE downloads ADD COLUMN ...`) in `Database::init()`. Updated `save_download`, `get_all_downloads`, `find_download_by_url`, and `Orchestrator::prebuffer_download` / `resume_download`.
   - Root Cause 3 (Infinite Stalled Retry Loop on Login Redirect): In `src/core/DownloadTask.cpp`, when Google returned HTTP 302 redirecting to `accounts.google.com/ServiceLogin` followed by HTTP 400, `fatal_auth_errors_` only checked for 401/403. Consequently, the worker spun in an infinite loop while the UI was stuck at `Receiving data...` with 0 bytes transferred.
   - Fix 3: Added `CURLINFO_EFFECTIVE_URL` detection for login redirects (`accounts.google.com`, `/login`, `/signin`) in both `probe_remote_file()` and `download_segment()`. Handled `redirected_to_login` or `http_code >= 400 && dl_bytes == 0` by breaking out of worker loops to prevent infinite retries with a clear message: `"Authentication required (Redirected to login)"`.
   - Fix 4 (Seamless Browser Fallback): In `src/net/ExtensionBridge.cpp`, if a probed download encounters auth failure or redirect to login, UDM returns `fallback_to_browser: true` and adds the URL to the bypass list. Chrome then seamlessly downloads it natively in the browser without cancelling.
2. Verification Cascade passed (5/5 unit & audit suites). App packaged, codesigned, installed, and launched.

## Current Milestones
- [x] Phase 1-25 complete.
- [x] Verification Cascade passed (5/5 test suites).
- [x] App rebuilt, packaged, codesigned, installed, and restarted.
