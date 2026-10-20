# Security & Threat Model — Universal Download Manager (UDM)

## 1. Local IPC & Privilege Boundaries
* The HTTP Extension Bridge binds strictly to `127.0.0.1` (localhost). It rejects all non-local connections.
* CORS headers restrict responses to extension origins and localhost.
* Input validation on `/add-download`: URLs must start with `http://`, `https://`, or `magnet:`. Malicious schemes like `file://` or shell injection attempts are rejected immediately.

## 2. Path Traversal & Disk Hygiene
* Destination paths are sanitized using `std::filesystem::weakly_canonical`. Writing to `/System`, `/Library`, or relative `../` directory climbing is prohibited.
* Temporary segment files are allocated with `.tbpart` extension and renamed atomically upon checksum validation.

## 3. Memory Safety
* Strict modern C++20 RAII: no raw pointers for resource ownership.
* Smart pointers (`std::unique_ptr`, `std::shared_ptr`) ensure zero memory leaks.
* Thread-safe access with `std::mutex` and `std::atomic`.
