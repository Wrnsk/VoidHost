#!/usr/bin/env python3
"""Minimal demo HTTP server for trying VoidHost without a real service."""

from __future__ import annotations

import json
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

HOST = "127.0.0.1"
DEFAULT_PORT = 8765


def read_port() -> int:
    if len(sys.argv) > 1:
        try:
            port = int(sys.argv[1])
            if 1 <= port <= 65535:
                return port
        except ValueError:
            pass

    config_path = Path(__file__).with_name("host.json")
    try:
        data = json.loads(config_path.read_text(encoding="utf-8"))
        port = int(data.get("port", DEFAULT_PORT))
        if 1 <= port <= 65535:
            return port
    except (OSError, ValueError, TypeError, json.JSONDecodeError):
        pass
    return DEFAULT_PORT


class DemoHandler(BaseHTTPRequestHandler):
    server_version = "VoidHostDemo/1.0"

    def do_GET(self) -> None:
        body = (
            "<!doctype html><html lang=\"ru\"><head><meta charset=\"utf-8\">"
            "<title>VoidHost Demo</title></head>"
            "<body style=\"font-family: sans-serif; background:#0a0a0a; color:#f5f5f5; padding:40px;\">"
            "<h1 style=\"color:#ff2a2a\">VoidHost demo server works</h1>"
            "<p>This page is served by <code>examples/demo-server/demo_server.py</code>.</p>"
            "</body></html>"
        ).encode("utf-8")
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, fmt: str, *args: object) -> None:
        print("HTTP " + (fmt % args), flush=True)


def main() -> int:
    port = read_port()
    server = ThreadingHTTPServer((HOST, port), DemoHandler)
    print(f"Demo server started: http://{HOST}:{port}", flush=True)
    print("Press Stop in VoidHost or Ctrl+C to stop.", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
        print("Demo server stopped", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
