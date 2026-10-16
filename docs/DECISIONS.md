# Architecture Decision Records (ADRs) — TurboBond C++

## ADR-001: Modern C++20 Standard
* **Context:** The previous Tauri/Rust implementation required a Webview runtime (WebKit) which increased RAM consumption to ~80-100MB and could feel web-like.
* **Decision:** Rebuild the application in Modern C++20 with native macOS AppKit.
* **Consequences:** Native OS memory usage (~15MB), zero webview runtime dependencies, instant sub-second startup time.

## ADR-002: Native macOS AppKit (Objective-C++) for Presentation
* **Context:** We evaluated Qt6 vs pure AppKit via Objective-C++.
* **Decision:** Use Objective-C++ (`.mm`) to interface C++20 engine classes directly with Apple's native AppKit (`NSWindow`, `NSTableView`, `NSVisualEffectView`).
* **Consequences:** Compiles directly with Apple Clang with zero external gigabyte-sized SDK downloads (Qt6), producing a compact ~5MB binary.

## ADR-003: Interface-Level Socket Binding via IP_BOUNDIF
* **Context:** Multi-NIC aggregation requires distributing parallel HTTP streams across Ethernet (`en7`) and Wi-Fi (`en0`).
* **Decision:** Use macOS BSD socket option `IP_BOUNDIF` and `CURLOPT_INTERFACE` to explicitly bind sockets to network interfaces by name/index.
