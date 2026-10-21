# Architecture Decision Records (ADRs)

### ADR-001: Automatic Header Dependency Tracking
- **Date**: 2026-10-21
- **Status**: Accepted & Implemented
- **Context**: Incremental compilation previously caused ODR / struct layout mismatches resulting in `EXC_BAD_ACCESS (SIGBUS)` on app launch.
- **Decision**: Embed `-MMD -MP` flags and `-include $(OBJS:.o=.d)` in `Makefile` to force automatic recompilation whenever `.hpp` or `.h` files change.

### ADR-002: YouTube SABR Rate-Limiting Bypass Strategy
- **Date**: 2026-10-21
- **Status**: Accepted
- **Context**: YouTube throttles web player clients down to ~20–100 KB/s using SABR streaming tokens. Passing `--no-cookies` worsens throttling by triggering anonymous bot heuristics.
- **Decision**: Configure `yt-dlp` in `DownloadTask.cpp` with `--extractor-args "youtube:player_client=android,web"`, `--throttled-rate 100K`, `-N 16`, and remove `--no-cookies`. Enable optional browser cookie import (`--cookies-from-browser`).

### ADR-003: Non-Destructive Duplicate Download Handling
- **Date**: 2026-10-21
- **Status**: Accepted
- **Context**: Adding duplicate URLs previously started redundant parallel downloads, and duplicate filenames on disk were silently overwritten.
- **Decision**: Implement a two-tiered conflict resolution:
  1. *Active Duplicate*: Intercept at Orchestrator level; notify user and focus existing task popout.
  2. *Completed / Disk Conflict*: Intercept at Confirmation Dialog and Orchestrator; prompt user with options (Replace, Auto-Rename `(1)`, Open File, Cancel).

### ADR-004: Persistent TCP Connection Preservation & Zero-Thrash Piece Processing
- **Date**: 2026-10-21
- **Status**: Accepted
- **Context**: Speeds dropped from 150 MB/s to 20–30 MB/s around 25% progress due to:
  1. Workers switching between `en0` and `en7` on each chunk, forcing `CURLOPT_INTERFACE` resets and socket teardown.
  2. `CURLE_WRITE_ERROR` on normal range completion mistakenly triggering `curl_easy_cleanup` instead of keeping the connection pool warm.
  3. Dynamic segment splitting prematurely truncating active workers' byte boundaries mid-flight, killing TCP cwnd.
  4. Synchronous unbatched SQLite transactions and per-chunk `fsync` freezing NVMe disk pipelines.
- **Decision**:
  1. Pin each worker thread to a dedicated network adapter for its entire lifetime.
  2. Only clean up / reset curl handles on actual network transport failures (e.g. timeout, connection lost), never on normal range boundaries.
  3. Prohibit mid-stream truncation of active worker ranges; idle workers wait or pick up truly failed chunks.
  4. Wrap SQLite segment persistence in `BEGIN IMMEDIATE TRANSACTION` / `COMMIT`, debounced asynchronously to the monitoring loop.
  5. Share open file descriptor across worker `pwrite` calls, eliminating per-chunk file open/close and blocking `fsync`.
