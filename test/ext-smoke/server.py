#!/usr/bin/env python3
"""Test server: serves pages/ on 127.0.0.1:PORT, records every request and every /log?msg
in one file. Lines: 'REQ <path>' and 'LOG <message>'. Usage: server.py PORT PAGES_DIR LOGFILE"""
import functools, http.server, sys, urllib.parse

port, root, logfile = int(sys.argv[1]), sys.argv[2], sys.argv[3]
out = open(logfile, "a", buffering=1)

class H(http.server.SimpleHTTPRequestHandler):
    def do_GET(self):
        if self.path.startswith("/log?"):
            out.write("LOG " + urllib.parse.unquote(self.path[5:]) + "\n")
            self.send_response(200)
            self.send_header("Access-Control-Allow-Origin", "*")
            self.send_header("Content-Length", "2")
            self.end_headers()
            self.wfile.write(b"ok")
            return
        out.write("REQ " + self.path + "\n")
        super().do_GET()
    def log_message(self, *a):
        pass

h = functools.partial(H, directory=root)
http.server.ThreadingHTTPServer(("127.0.0.1", port), h).serve_forever()
