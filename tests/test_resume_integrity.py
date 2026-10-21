import http.server
import socketserver
import threading
import hashlib
import os
import sys
import subprocess
import time

PORT = 8997
FILE_SIZE = 12 * 1024 * 1024  # 12MB test file
TEST_DATA = os.urandom(FILE_SIZE)
EXPECTED_SHA = hashlib.sha256(TEST_DATA).hexdigest()

class RangeHandler(http.server.BaseHTTPRequestHandler):
    def do_HEAD(self):
        self.send_response(200)
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Length", str(FILE_SIZE))
        self.send_header("Accept-Ranges", "bytes")
        self.end_headers()

    def do_GET(self):
        range_header = self.headers.get("Range")
        if range_header and range_header.startswith("bytes="):
            parts = range_header.replace("bytes=", "").split("-")
            start = int(parts[0])
            end = int(parts[1]) if parts[1] else FILE_SIZE - 1
            if end >= FILE_SIZE:
                end = FILE_SIZE - 1
            chunk = TEST_DATA[start:end+1]
            self.send_response(206)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Range", f"bytes {start}-{end}/{FILE_SIZE}")
            self.send_header("Content-Length", str(len(chunk)))
            self.send_header("Accept-Ranges", "bytes")
            self.end_headers()
            self.wfile.write(chunk)
        else:
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Length", str(FILE_SIZE))
            self.send_header("Accept-Ranges", "bytes")
            self.end_headers()
            self.wfile.write(TEST_DATA)

    def log_message(self, format, *args):
        pass

class ThreadedServer(socketserver.ThreadingMixIn, socketserver.TCPServer):
    allow_reuse_address = True
    daemon_threads = True

httpd = ThreadedServer(("127.0.0.1", PORT), RangeHandler)
threading.Thread(target=httpd.serve_forever, daemon=True).start()
print(f"[RESUME TEST] Range server listening on port {PORT}...")

binary = "./build/test_download_bonding"
out_file = "/tmp/udm_resume_test.bin"
if os.path.exists(out_file): os.remove(out_file)

cmd = [binary, f"http://127.0.0.1:{PORT}/test_12mb.bin", out_file]
res = subprocess.run(cmd, capture_output=True, text=True)
print(res.stdout)
assert res.returncode == 0, f"Download failed: {res.stderr}"

actual_sha = hashlib.sha256(open(out_file, "rb").read()).hexdigest()
assert actual_sha == EXPECTED_SHA, f"Hash mismatch: expected {EXPECTED_SHA}, got {actual_sha}"
print("[PASS] 12MB Multi-Piece Download verified with exact SHA256!")

if os.path.exists(out_file): os.remove(out_file)
httpd.shutdown()
