#!/usr/bin/env python3
"""
tools/serve-web.py

Tiny static file server for a Nezumi web build. Serves the directory with the
right MIME types (application/wasm lets the browser stream-compile) and no
caching, and prints a URL for every .html page found.

Usage: tools/serve-web.py [dir] [--port N] [--bind ADDR]

  dir   Folder to serve (default: .build/web-release/examples/bin)
"""

import argparse
import functools
import http.server
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


class Handler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {
        **http.server.SimpleHTTPRequestHandler.extensions_map,
        ".wasm": "application/wasm",
        ".js": "text/javascript",
        ".data": "application/octet-stream",
    }

    def end_headers(self):
        self.send_header("Cache-Control", "no-store, max-age=0")
        super().end_headers()

    def log_message(self, fmt, *args):
        sys.stderr.write("%s\n" % (fmt % args))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("dir", nargs="?", default=os.path.join(ROOT, ".build", "web-release", "examples", "bin"))
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--bind", default="127.0.0.1")
    args = ap.parse_args()

    if not os.path.isdir(args.dir):
        sys.exit(f"serve-web: not a directory: {args.dir} (build first: tools/build-web.sh)")

    pages = sorted(f for f in os.listdir(args.dir) if f.endswith(".html"))
    print(f"Serving {args.dir}")
    for p in pages:
        print(f"  http://{args.bind}:{args.port}/{p}")
    if not pages:
        print("  (no .html files found)")
    sys.stdout.flush()

    handler = functools.partial(Handler, directory=args.dir)
    with http.server.ThreadingHTTPServer((args.bind, args.port), handler) as httpd:
        try:
            httpd.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
