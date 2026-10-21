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
