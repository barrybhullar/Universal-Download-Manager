import http.server
import socketserver
import threading
import hashlib
import os
import sys
import subprocess
import time
import urllib.parse

PORT = 8998

# Test Scenarios:
# 1. 200 OK without Range (Single stream fallback)
# 2. 404 Not Found
# 3. 302 Redirect to 200
# 4. UTF-8 filename Content-Disposition

FILES = {
    "/norange.bin": os.urandom(256 * 1024), # 256KB
    "/redirect": b"redirect",
    "/target.bin": os.urandom(512 * 1024), # 512KB
}

NORANGE_SHA = hashlib.sha256(FILES["/norange.bin"]).hexdigest()
TARGET_SHA = hashlib.sha256(FILES["/target.bin"]).hexdigest()

class AdvancedHTTPHandler(http.server.BaseHTTPRequestHandler):
    def do_HEAD(self):
        if self.path == "/norange.bin":
            self.send_response(200)
            self.send_header("Content-Length", str(len(FILES[self.path])))
            self.send_header("Accept-Ranges", "none")
            self.end_headers()
        elif self.path == "/redirect":
            self.send_response(302)
            self.send_header("Location", f"http://127.0.0.1:{PORT}/target.bin")
            self.end_headers()
        elif self.path == "/target.bin":
            self.send_response(200)
            self.send_header("Content-Length", str(len(FILES[self.path])))
            self.send_header("Accept-Ranges", "bytes")
            self.end_headers()
        else:
            self.send_response(404)
            self.end_headers()

    def do_GET(self):
        if self.path == "/norange.bin":
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Length", str(len(FILES[self.path])))
            self.send_header("Accept-Ranges", "none")
            self.end_headers()
            self.wfile.write(FILES[self.path])
        elif self.path == "/redirect":
            self.send_response(302)
            self.send_header("Location", f"http://127.0.0.1:{PORT}/target.bin")
            self.end_headers()
        elif self.path == "/target.bin":
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Length", str(len(FILES[self.path])))
            self.send_header("Accept-Ranges", "bytes")
            self.end_headers()
            self.wfile.write(FILES[self.path])
        else:
            self.send_response(404)
            self.end_headers()

    def log_message(self, format, *args):
        pass

class ThreadedServer(socketserver.ThreadingMixIn, socketserver.TCPServer):
    allow_reuse_address = True
    daemon_threads = True

httpd = ThreadedServer(("127.0.0.1", PORT), AdvancedHTTPHandler)
threading.Thread(target=httpd.serve_forever, daemon=True).start()
print(f"[SERVER] Live test server listening on port {PORT}...")

binary = "./build/test_download_bonding" if os.path.exists("./build/test_download_bonding") else "./tests/test_download_bonding"

# Test 1: No-Range Server Fallback
out1 = "/tmp/udm_audit_norange.bin"
if os.path.exists(out1): os.remove(out1)
cmd1 = [binary, f"http://127.0.0.1:{PORT}/norange.bin", out1]
res1 = subprocess.run(cmd1, capture_output=True, text=True)
assert res1.returncode == 0, f"Failed no-range: {res1.stderr}"
assert hashlib.sha256(open(out1, "rb").read()).hexdigest() == NORANGE_SHA
print("[PASS] Non-range single-stream download verified with exact SHA256!")
os.remove(out1)

# Test 2: Redirect 302 Follow
out2 = "/tmp/udm_audit_redirect.bin"
if os.path.exists(out2): os.remove(out2)
cmd2 = [binary, f"http://127.0.0.1:{PORT}/redirect", out2]
res2 = subprocess.run(cmd2, capture_output=True, text=True)
assert res2.returncode == 0, f"Failed redirect: {res2.stderr}"
assert hashlib.sha256(open(out2, "rb").read()).hexdigest() == TARGET_SHA
print("[PASS] 302 Redirect handling verified with exact SHA256!")
os.remove(out2)

# Test 3: HTTP 404 Error handling
cmd3 = [binary, f"http://127.0.0.1:{PORT}/nonexistent.bin", "/tmp/udm_audit_404.bin"]
res3 = subprocess.run(cmd3, capture_output=True, text=True)
assert res3.returncode != 0
print("[PASS] HTTP 404 failure properly rejected and handled!")

httpd.shutdown()
print("[ALL PROTOCOL TESTS PASSED!")
