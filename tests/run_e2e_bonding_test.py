import http.server
import socketserver
import threading
import hashlib
import os
import sys
import subprocess
import time

PORT = 8999
FILE_SIZE = 5 * 1024 * 1024 # 5 MB
TEST_FILE = "/tmp/udm_e2e_source.bin"
OUT_FILE = "/tmp/udm_e2e_downloaded.bin"

# 1. Generate test file
print("[E2E] Generating 5MB random test file...")
data = os.urandom(FILE_SIZE)
with open(TEST_FILE, "wb") as f:
    f.write(data)
expected_sha = hashlib.sha256(data).hexdigest()
print(f"[E2E] Expected SHA256: {expected_sha}")

# 2. HTTP Server with Range support
class RangeHTTPRequestHandler(http.server.BaseHTTPRequestHandler):
    def do_HEAD(self):
        if self.path == "/testfile.bin":
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Length", str(FILE_SIZE))
            self.send_header("Accept-Ranges", "bytes")
            self.end_headers()
        else:
            self.send_response(404)
            self.end_headers()

    def do_GET(self):
        if self.path != "/testfile.bin":
            self.send_response(404)
            self.end_headers()
            return

        range_header = self.headers.get('Range', None)
        if range_header and range_header.startswith('bytes='):
            # Parse Range
            parts = range_header[6:].split('-')
            start = int(parts[0]) if parts[0] else 0
            end = int(parts[1]) if parts[1] else FILE_SIZE - 1
            if end >= FILE_SIZE: end = FILE_SIZE - 1
            chunk_len = end - start + 1

            self.send_response(206)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Range", f"bytes {start}-{end}/{FILE_SIZE}")
            self.send_header("Content-Length", str(chunk_len))
            self.send_header("Accept-Ranges", "bytes")
            self.end_headers()
            self.wfile.write(data[start:end+1])
        else:
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Length", str(FILE_SIZE))
            self.send_header("Accept-Ranges", "bytes")
            self.end_headers()
            self.wfile.write(data)

    def log_message(self, format, *args):
        # Suppress noisy logs
        pass

class ThreadedTCPServer(socketserver.ThreadingMixIn, socketserver.TCPServer):
    allow_reuse_address = True
    daemon_threads = True
    request_queue_size = 64

httpd = ThreadedTCPServer(("127.0.0.1", PORT), RangeHTTPRequestHandler)
server_thread = threading.Thread(target=httpd.serve_forever, daemon=True)
server_thread.start()
print(f"[E2E] Range-capable test HTTP server listening on port {PORT}...")

# 3. Run test_download_bonding
binary = "./build/test_download_bonding" if os.path.exists("./build/test_download_bonding") else "./tests/test_download_bonding"
cmd = [binary, f"http://127.0.0.1:{PORT}/testfile.bin", OUT_FILE]
print(f"[E2E] Running: {' '.join(cmd)}")
ret = subprocess.run(cmd)

httpd.shutdown()

if ret.returncode != 0:
    print(f"[FAIL] test_download_bonding failed with exit code {ret.returncode}")
    sys.exit(1)

# 4. Verify file integrity
if not os.path.exists(OUT_FILE):
    print(f"[FAIL] Output file {OUT_FILE} was not created!")
    sys.exit(1)

with open(OUT_FILE, "rb") as f:
    downloaded_data = f.read()

actual_sha = hashlib.sha256(downloaded_data).hexdigest()
print(f"[E2E] Downloaded SHA256: {actual_sha}")

if actual_sha != expected_sha:
    print(f"[FAIL] SHA256 MISMATCH!\nExpected: {expected_sha}\nActual:   {actual_sha}")
    sys.exit(1)

print("[SUCCESS] SHA256 EXACT MATCH! File downloaded and bonded with full byte-level integrity.")
os.remove(TEST_FILE)
os.remove(OUT_FILE)
sys.exit(0)
