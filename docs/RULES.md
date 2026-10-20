# Project Rules & Technical Constraints — Universal Download Manager (UDM)

## 1. C++20 Standards & Memory Safety
* Strict C++20 standard (`-std=c++20`).
* **Zero Naked New/Delete:** All dynamic allocations must use `std::make_unique` or `std::make_shared`.
* **Zero Pointer Arithmetic:** Pointers must never be indexed like arrays; use `std::span` or `std::vector`.
* **Compiler Flags:** Always compile with `-Wall -Wextra -Wpedantic` to prevent undefined behavior.

## 2. macOS Platform Integration
* Traffic light controls (close, minimize, zoom) must integrate natively into the top window chrome.
* All GUI code in `.mm` (Objective-C++) files must interact with the main thread using `dispatch_async(dispatch_get_main_queue(), ^{ ... })`.

## 3. Security & Access Control Rules
* Path Traversal Protection: Destination directories must be strictly validated with `std::filesystem::canonical` to prevent writing outside the user's downloads folder.
* Local Bridge Security: The HTTP bridge on port `41785` must bind ONLY to `127.0.0.1` (loopback) to prevent remote network access.
* RBAC: Standard user processes cannot delete system files or escalate permissions.
