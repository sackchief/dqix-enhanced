#!/usr/bin/env python3
"""A stand-in for GitHub and a cloud drive over TLS, for tests/music_store/test.sh:
  /catalog.txt -> 302 to /real/catalog.txt, sent in chunks (Transfer-Encoding: chunked)
  /pack.zip    -> the zip (Content-Length)
  /page        -> a web page (a link not shared with everyone gives one)
usage: server.py cert key port folder"""
import http.server, ssl, sys, os
cert, key, port, folder = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): print("request:", self.path, flush=True)
    def do_GET(self):
        if self.path == "/catalog.txt":
            self.send_response(302); self.send_header("Location", "/real/catalog.txt"); self.send_header("Content-Length", "0"); self.end_headers(); return
        if self.path == "/real/catalog.txt":
            body = open(os.path.join(folder, "catalog.txt"), "rb").read()
            self.send_response(200); self.send_header("Transfer-Encoding", "chunked"); self.end_headers()
            for i in range(0, len(body), 50): c = body[i:i + 50]; self.wfile.write(b"%x\r\n%s\r\n" % (len(c), c))
            self.wfile.write(b"0\r\n\r\n"); return
        if self.path == "/pack.zip" or self.path == "/page":
            body = open(os.path.join(folder, "pack.zip"), "rb").read() if self.path == "/pack.zip" else b"<!DOCTYPE html><html>Sign in</html>"
            self.send_response(200); self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body); return
        self.send_response(404); self.send_header("Content-Length", "0"); self.end_headers()
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); ctx.load_cert_chain(cert, key)
srv = http.server.ThreadingHTTPServer(("127.0.0.1", port), H); srv.socket = ctx.wrap_socket(srv.socket, server_side=True)
print("ready", flush=True); srv.serve_forever()
