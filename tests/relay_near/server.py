#!/usr/bin/env python3
"""A stand-in relay over TLS for tests/relay_near/test.sh: /near/<code> answers the text given on the
command line (an address, "-", or anything else); /room/... (a host) gets RM_OK and its request line is
printed (to see &lan=). usage: server.py cert key port near-answer"""
import base64, hashlib, socket, ssl, struct, sys

cert, key, port, answer = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.load_cert_chain(cert, key)
srv = socket.socket(); srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(("127.0.0.1", port)); srv.listen(4)
print("ready", flush=True)

def frame(payload):
    n = len(payload)
    return b"\x82" + (bytes([n]) if n < 126 else b"\x7e" + struct.pack(">H", n)) + payload

while True:
    raw, _ = srv.accept()
    try: c = ctx.wrap_socket(raw, server_side=True)
    except ssl.SSLError: raw.close(); continue
    head = b""
    while not head.endswith(b"\r\n\r\n"): head += c.recv(1)
    lines = head.decode().split("\r\n")
    print("request:", lines[0], flush=True)
    k = [l.split(": ")[1] for l in lines if l.lower().startswith("sec-websocket-key")][0]
    acc = base64.b64encode(hashlib.sha1((k + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest()).decode()
    c.sendall(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n" % acc).encode())
    c.sendall(frame(answer.encode()) if " /near/" in lines[0] else frame(bytes([3, 0])))
    try:
        while c.recv(4096): pass
    except (ssl.SSLError, ConnectionError, OSError): pass
    c.close()
