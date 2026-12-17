"""Show the camera in a browser, through the gsm_sender board's USB port.

usage: pip install pyserial
       python live_view.py COM5      (then open http://127.0.0.1:8080)
"""
import http.server
import sys
import threading
import time

import serial

if len(sys.argv) != 2:
    sys.exit(__doc__)

latest = b""
PAGE = (b"<body style='margin:0;background:#111'>"
        b"<img id=i style='width:640px;display:block;margin:auto'><script>let n=0;"
        b"function f(){i.src='cam.jpg?'+(n++)};i.onload=()=>setTimeout(f,60);"
        b"i.onerror=()=>setTimeout(f,300);f()</script></body>")


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        jpg = self.path.startswith("/cam.jpg")
        body = latest if jpg else PAGE
        self.send_response(200 if body else 503)
        self.send_header("Content-Type", "image/jpeg" if jpg else "text/html")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)


port = serial.Serial(sys.argv[1], 115200, timeout=4)
server = http.server.ThreadingHTTPServer(("127.0.0.1", 8080), Handler)
threading.Thread(target=server.serve_forever, daemon=True).start()
print("open http://127.0.0.1:8080  (Ctrl+C to stop)")
time.sleep(2)
while True:
    port.reset_input_buffer()
    port.write(b"p")
    t0 = time.time()
    while time.time() - t0 < 4:
        line = port.readline()
        if line.startswith(b"JPEG_BIN"):
            data = port.read(int(line.split()[1]))
            if data[:2] == b"\xff\xd8" and data[-2:] == b"\xff\xd9":
                latest = data
            break
