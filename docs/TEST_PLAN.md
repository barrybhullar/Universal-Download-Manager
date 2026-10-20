# Test Plan — Universal Download Manager (UDM)

## 1. Automated Unit & Integration Tests
* `test_adapters`: Verify `getifaddrs` correctly enumerates `en7` (Ethernet) and `en0` (Wi-Fi) and ignores loopback.
* `test_database`: Verify SQLite3 initializes schema, saves downloads, and updates progress with atomic transactions.
* `test_deduplication`: Verify rapid dual addition of identical URL returns the same task ID.
* `test_bridge`: Verify HTTP `GET /health` on `127.0.0.1:41785` returns 200 OK with valid JSON.

## 2. Real Download & Bonding Validation
* Download a 50MB test payload (`https://speed.cloudflare.com/__down?bytes=50000000`).
* Monitor interface counters via `netstat -I en7` and `netstat -I en0` to confirm dual-NIC packet distribution.
* Inspect RAM consumption via `ps -o rss -p <PID>` to confirm RSS remains below 25MB.
