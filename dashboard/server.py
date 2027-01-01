#!/usr/bin/env python3

import json
import os
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit


DASHBOARD_DIR = Path(__file__).resolve().parent
STATE_FILE = DASHBOARD_DIR / "state.json"


class DashboardHandler(SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=str(DASHBOARD_DIR), **kwargs)

    def do_GET(self):
        request_path = urlsplit(self.path).path
        if request_path == "/api/state":
            self.send_state()
            return
        if request_path == "/":
            self.path = "/index.html"
        super().do_GET()

    def send_state(self):
        try:
            with STATE_FILE.open("r", encoding="utf-8") as state_file:
                state = json.load(state_file)
        except FileNotFoundError:
            self.send_json(
                503,
                {
                    "error": (
                        "Dashboard data is not available yet. "
                        "Start trade_app.exe from the project directory."
                    )
                },
            )
            return
        except (OSError, json.JSONDecodeError) as error:
            self.send_json(503, {"error": f"Unable to read dashboard data: {error}"})
            return

        self.send_json(200, state)

    def send_json(self, status, data):
        payload = json.dumps(data, separators=(",", ":")).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(payload)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(payload)


def main():
    port = int(os.environ.get("DASHBOARD_PORT", "8765"))
    server = ThreadingHTTPServer(("127.0.0.1", port), DashboardHandler)
    print(f"Dashboard listening at http://127.0.0.1:{port}")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nDashboard server stopped.")
    finally:
        server.server_close()


if __name__ == "__main__":
    main()
