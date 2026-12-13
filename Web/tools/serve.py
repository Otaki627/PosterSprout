# Local test server for the Poster Rain site.
#   python tools/serve.py            -> only this PC      (http://127.0.0.1:8765/)
#   python tools/serve.py --lan      -> phones on the same Wi-Fi too (prints the address to open)
# Only the site's own files are served: tools/, the full-size assets/ and the backups are refused.
import http.server, os, socket, sys

PORT = 8765
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))   # the Web folder
BLOCKED = ('/tools', '/assets/', '/assets?', '/start_')

class Handler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *a, **k):
        super().__init__(*a, directory=ROOT, **k)

    def do_GET(self):
        path = self.path.split('?', 1)[0].lower()
        if path.startswith(BLOCKED) or path == '/assets' or '/.' in path:
            self.send_error(404)
            return
        super().do_GET()

    def do_HEAD(self):
        self.do_GET()

    def end_headers(self):
        self.send_header('Cache-Control', 'no-cache')   # always the newest files while testing
        super().end_headers()

class Server(http.server.ThreadingHTTPServer):
    # The page asks for about 40 files at once, each on its own connection. With Python's default waiting line (5)
    # a load was now and then refused (ERR_CONNECTION_REFUSED) and the 3D did not start; a longer line avoids that.
    request_queue_size = 128

def lan_ip():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(('10.255.255.255', 1))
        return s.getsockname()[0]
    except OSError:
        return '127.0.0.1'
    finally:
        s.close()

if __name__ == '__main__':
    lan = '--lan' in sys.argv
    host = '0.0.0.0' if lan else '127.0.0.1'
    httpd = Server((host, PORT), Handler)
    print('PC:    http://127.0.0.1:%d/' % PORT, flush=True)
    if lan:
        print('PHONE: http://%s:%d/   (same Wi-Fi)' % (lan_ip(), PORT), flush=True)
    print('Close this window (or Ctrl+C) to stop.', flush=True)
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        pass
