#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Opt-in integration test: requires Bubblewrap and unprivileged user namespaces."""
import base64
import hashlib
import html as html_lib
import http.server
import pathlib
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import zlib


def pixel_reader(path):
    png = path.read_bytes()
    assert png[:8] == b"\x89PNG\r\n\x1a\n"
    pos = 8
    compressed = bytearray()
    while pos < len(png):
        length, kind = struct.unpack_from(">I4s", png, pos)
        if kind == b"IHDR":
            width, height = struct.unpack_from(">II", png, pos + 8)
            assert png[pos + 16:pos + 21] == bytes((8, 2, 0, 0, 0))
        elif kind == b"IDAT":
            compressed.extend(png[pos + 8:pos + 8 + length])
        pos += 12 + length
    pixels = zlib.decompress(compressed)
    assert len(pixels) == (width * 3 + 1) * height

    def pixel(x, y):
        row = y * (width * 3 + 1)
        assert pixels[row] == 0
        start = row + 1 + 3 * x
        return tuple(pixels[start:start + 3])

    return pixel


def main(binary, tab_test, script_tests):
    seen = []
    posts = []
    cookie_headers = []
    pcm = b"P3\n1 1\n255\n255 0 0\n"

    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self, *_):
            pass

        def do_POST(self):
            try:
                length = int(self.headers.get("Content-Length", "0"))
            except (TypeError, ValueError):
                length = -1
            if length < 0 or length > 256 * 1024:
                self.send_response(413)
                self.end_headers()
                return
            body = self.rfile.read(length) if length else b""
            posts.append((self.path, body.decode("utf-8", "replace")))
            self._serve(body)

        def do_GET(self):
            self._serve()

        def _serve(self, request_body=b""):
            side = self.server.side
            seen.append((side, self.path))
            cookie = self.headers.get("Cookie")
            if cookie:
                cookie_headers.append((self.path, cookie))
            status = 200
            extra_headers = []
            if side == "A" and self.path in ("/start", "/tabs"):
                self.send_response(302)
                path = "/sub/page" if self.path == "/start" else "/sub/tab-start"
                self.send_header("Location", b_url + path)
                self.end_headers()
                return
            if side == "B" and self.path == "/sub/redirect":
                self.send_response(302)
                self.send_header("Location", a_url + "/must-not-follow")
                self.end_headers()
                return
            if side == "B" and self.path == "/cookie-redirect":
                self.send_response(302)
                self.send_header("Set-Cookie", "hop=1; Path=/")
                self.send_header("Location", "/cookie-whoami?from=redirect")
                self.end_headers()
                return
            if side == "B" and self.path == "/cookie-cross-redirect":
                self.send_response(302)
                self.send_header("Set-Cookie", "cross=1; Path=/")
                self.send_header("Location", a_url + "/cookie-cross-seen")
                self.end_headers()
                return
            if side == "B" and self.path == "/cookie-post-redirect":
                self.send_response(303)
                self.send_header("Set-Cookie", "posted=1; Path=/")
                self.send_header("Location", "/cookie-whoami?from=post")
                self.end_headers()
                return
            if side == "B" and self.path == "/sub/fetch-redirect":
                self.send_response(302)
                self.send_header("Location", b_url + "/must-not-fetch-redirect")
                self.end_headers()
                return
            if side == "B" and self.path in ("/external-start", "/scripts/redirect.js"):
                self.send_response(302)
                path = "/scripts/page" if self.path == "/external-start" else "/scripts/must-not-follow.js"
                self.send_header("Location", b_url + path)
                self.end_headers()
                return
            if side == "B" and self.path == "/scripts/page":
                html = f"""<title>External scripts off</title>
                    <style>body{{margin:0;background:#003300}} a{{display:block;height:32px}}</style>
                    <a id=go href=/must-not-navigate>Click</a>
                    <script>var order = 'I'; var title = document.querySelector('title');</script>
                    <script defer src=deferred.js></script>
                    <script src=first.js>order += 'inline-src-must-not-run';</script>
                    <script src=wrong-mime.js></script>
                    <script src=redirect.js></script>
                    <script src='{a_url}/must-not-load.js'></script>
                    <script src='file:///not-a-script'></script>
                    <script src='data:text/javascript,order%2B%3Dbad'></script>
                    <script async src=must-not-load-async.js></script>
                    <script integrity='sha256-test' src=must-not-load-integrity.js></script>
                    <script type=importmap src=must-not-load-importmap.js></script>
                    <script>
                      order += 'X';
                      document.addEventListener('DOMContentLoaded', function () {{
                        title.textContent = 'Ready ' + order;
                      }});
                    </script>"""
                media, payload = "text/html; charset=utf-8", html.encode()
            elif side == "B" and self.path == "/scripts/first.js":
                media = "Application/JavaScript; charset=windows-1252"
                payload = b"""order += 'caf\xe9' === 'caf\\u00e9' ? 'F' : '!';
                    document.getElementById('go').addEventListener('click', function (e) {
                      e.preventDefault();
                      title.textContent = 'Clicked ' + order;
                      document.body.setAttribute('style', 'background:#000088;margin:0');
                    });"""
            elif side == "B" and self.path == "/scripts/wrong-mime.js":
                media, payload = "text/plain", b"order += 'wrong-MIME';"
            elif side == "B" and self.path == "/scripts/deferred.js":
                media, payload = "text/javascript", b"order += 'D';"
            elif side == "B" and self.path == "/modules/page":
                html = f"""<title>Modules off</title>
                    <style>body{{margin:0;background:#003300}} a{{display:block;height:32px}}</style>
                    <a id=go href=/must-not-navigate>Click</a>
                    <script>
                      var order = 'I';
                      document.addEventListener('DOMContentLoaded', function () {{
                        document.querySelector('title').textContent = 'Ready ' + order + ' ' + window.answer;
                      }});
                    </script>
                    <script type=module src=entry.js></script>
                    <script type=module src=entry.js></script>
                    <script type=module>import {{ theme }} from './parts/theme.js'; order += theme ? 'T' : '!';</script>
                    <script nomodule src=must-not-fetch-legacy.js></script>
                    <script type=module>import '{a_url}/must-not-load-module.js';</script>
                    <script type=module>import './not-js.js';</script>
                    <script type=module>import 'bare-name';</script>"""
                media, payload = "text/html; charset=utf-8", html.encode()
            elif side == "B" and self.path == "/modules/entry.js":
                media = "text/javascript"
                payload = b"""import { theme } from './parts/theme.js';
                    order += 'M';
                    window.answer = theme?.n ?? 0;
                    document.getElementById('go').addEventListener('click', event => {
                      event.preventDefault();
                      Promise.resolve(theme).then(({color}) => {
                        document.querySelector('title').textContent = `Promise ${order} ${window.answer}`;
                        document.body.setAttribute('style', `background:${color};margin:0`);
                      });
                    });"""
            elif side == "B" and self.path == "/modules/parts/theme.js":
                media, payload = "text/javascript", b"import { n } from '../number.js'; export const theme = {n, color:'#440088'};"
            elif side == "B" and self.path == "/modules/number.js":
                media, payload = "text/javascript", b"export const n = 42;"
            elif side == "B" and self.path == "/modules/not-js.js":
                media, payload = "text/plain", b"order += '!';"
            elif self.path == "/scripted":
                media = "text/html; charset=utf-8"
                payload = b"""<title>Scripts off</title><style>body{margin:0} a{display:block;height:32px}</style>
                    <a id=go href=/must-not-navigate>Click</a><a id=busy href=/must-not-navigate>Busy</a>
                    <script>
                    var state = 0;
                    var title = document.querySelector('title');
                    document.addEventListener('DOMContentLoaded', function () {
                      document.cookie = 'iso=1; path=/';
                      document.title = 'Script ready ' + document.cookie;
                      var added = document.createElement('div');
                      added.setAttribute('style', 'position:absolute;left:120px;top:120px;width:8px;height:8px;background:#0000aa');
                      document.body.appendChild(added);
                      document.body.setAttribute('style', 'background:#003300;margin:0');
                    });
                    document.getElementById('go').addEventListener('click', function (e) {
                      e.preventDefault();
                      ++state;
                      title.textContent = 'Clicked';
                      document.body.setAttribute('style', 'background:#000088;margin:0');
                      setTimeout(function () {
                        title.textContent = state === 1 ? 'Timer after click' : 'Wrong document state';
                        document.body.setAttribute('style', 'background:#880000;margin:0');
                      }, 100);
                    });
                    document.getElementById('busy').addEventListener('click', function () { while (true) {} });
                    </script>"""
            elif side == "B" and self.path == "/sub/page":
                html = f"""<link rel=stylesheet href=good.css>
                    <link rel=stylesheet href=wrong-type>
                    <img src=red.ppm><img src=redirect>
                    <img src='{a_url}/must-not-load'>
                    <div style="position:absolute;left:20px;top:20px;width:8px;height:8px;background-image:url(red.ppm)"></div>
                    <div style="position:absolute;left:40px;top:20px;width:22px;height:10px;display:grid;grid-template-columns:[one] 10px [two] 10px [three];gap:2px;grid-auto-rows:10px">
                      <div style="background:#00ff00;grid-column:two"></div>
                      <div style="background:#ff00ff"></div>
                      <div style="background:#ffff00;grid-row:2;grid-column:1/3"></div></div>
                    <script>document.body.textContent='should never run';</script>"""
                media, payload = "text/html; charset=utf-8", html.encode()
            elif side == "B" and self.path == "/sub/tab-start":
                media = "text/html; charset=utf-8"
                payload = b"""<title>Isolated start</title><link rel=stylesheet href=tab-assets.css>
                    <style>body{margin:0;background:#003300} a{display:block;height:28px}</style>
                    <a href=#target>Jump</a><a href=tab-next>Next</a>
                    <a href=file:///etc/passwd>Local file</a>
                    <div style='height:600px'></div><div id=target style='height:28px'>Target</div>
                    <a href=tab-next>Next from below</a><div style='height:420px'></div>
                    <script>document.title='remote script ran';</script>"""
            elif side == "B" and self.path == "/sub/font-start":
                media = "text/html; charset=utf-8"
                payload = b"""<title>Outline font</title>
                    <style>html,body{margin:0;background:#ffffff}
                    p{margin:8px;font:36px 'DejaVu Sans',sans-serif;color:#112233}</style>
                    <p>Hello AVAV 0123</p>"""
            elif side == "B" and self.path == "/sub/fetch-start":
                media = "text/html; charset=utf-8"
                payload = """<title>Fetch off</title>
                    <style>body{margin:0;background:#003300} a{display:block;height:32px}</style>
                    <a id=go href=/must-not-navigate>Fetch</a>
                    <script>
                    var title = document.querySelector('title');
                    Promise.all([
                      fetch('fetch-data.json').then(function (r) {
                        if (!r.ok || r.status !== 200 || r.type !== 'basic' ||
                            String(r.headers.get('Content-Type')).indexOf('application/json') !== 0 ||
                            r.headers.get('X-Other') !== null) throw new Error('json response');
                        return r.json();
                      }).then(function (data) { return 'json-' + data.answer; }),
                      fetch('/sub/fetch-text', {method: 'GET'}).then(function (r) {
                        return r.text();
                      }).then(function (text) { return text === 'héllo fetch' ? 'text-ok' : 'text-bad'; }),
                      fetch('/sub/fetch-missing').then(function (r) {
                        return r.text().then(function (text) {
                          return 'missing-' + (r.ok ? 'ok' : 'no') + '-' + r.status + '-' + text;
                        });
                      }),
                      fetch('/sub/fetch-redirect').then(function () { return 'redirect-bad'; },
                                                       function () { return 'redirect-denied'; }),
                      fetch('@A_URL@/must-not-fetch').then(function () { return 'cross-bad'; },
                                                          function () { return 'cross-denied'; }),
                      fetch('/sub/fetch-data.json', {method: 'POST'}).then(
                        function () { return 'post-bad'; }, function () { return 'post-denied'; })
                    ]).then(function (values) {
                      title.textContent = 'F:' + values.join('|');
                      document.body.setAttribute('style', 'background:#000088;margin:0');
                    }, function (e) { title.textContent = 'F-error:' + String(e); });
                    document.getElementById('go').addEventListener('click', function (event) {
                      event.preventDefault();
                      fetch('/sub/fetch-after-click').then(function (r) { return r.text(); }).then(
                        function (text) {
                          title.textContent = 'Clicked ' + text;
                          document.body.setAttribute('style', 'background:#880000;margin:0');
                        });
                    });
                    </script>""".replace("@A_URL@", a_url).encode()
            elif side == "B" and self.path == "/sub/fetch-data.json":
                media, payload = "application/json; charset=utf-8", b'{"answer":42}'
            elif side == "B" and self.path == "/sub/fetch-text":
                media, payload = "text/plain; charset=utf-8", "héllo fetch".encode()
            elif side == "B" and self.path == "/sub/fetch-missing":
                status, media, payload = 404, "text/plain; charset=utf-8", b"missing"
            elif side == "B" and self.path == "/sub/fetch-after-click":
                media, payload = "text/plain; charset=utf-8", b"after-fetch"
            elif side == "B" and self.path == "/sub/form-start":
                media = "text/html; charset=utf-8"
                payload = f"""<title>Form isolated</title>
                    <style>html,body{{margin:0;background:#ffffff}}
                    form{{margin:0;padding:0}}
                    button{{display:block;height:32px;width:160px;margin:0;padding:0;border:0}}
                    input{{display:none}}</style>
                    <form action=/sub/form-multipart method=post enctype='multipart/form-data'>
                      <input type=hidden name=m value=1>
                      <button>MultiForm</button></form>
                    <form action=/sub/form-result method=get>
                      <input type=hidden name=q value='hello world'>
                      <input type=hidden name=c value=1>
                      <button>GetForm</button></form>
                    <form action=/sub/form-post method=post>
                      <input type=hidden name=n value=one>
                      <input type=hidden name=u value='caf\u00e9'>
                      <button>PostForm</button></form>
                    <form action='{a_url}/steal' method=post>
                      <input type=hidden name=secret value=1>
                      <button>BadForm</button></form>""".encode()
            elif side == "B" and self.path.startswith("/sub/form-result"):
                media = "text/html; charset=utf-8"
                payload = b"<title>Form got</title><p id=done>Got</p>"
            elif side == "B" and self.path == "/sub/form-post":
                media = "text/html; charset=utf-8"
                payload = b"<title>Form posted</title><p id=done>Posted</p>"
            elif side == "B" and self.path == "/sub/form-multipart":
                ctype = self.headers.get("Content-Type", "")
                text = request_body.decode("utf-8", "replace")
                good = (ctype.startswith("multipart/form-data; boundary=") and
                        'Content-Disposition: form-data; name="m"' in text and
                        "\r\n\r\n1\r\n" in text)
                media = "text/html; charset=utf-8"
                payload = f"<title>{'Multipart OK' if good else 'Multipart BAD'}</title>".encode()
            elif side == "B" and self.path == "/sub/form-script":
                media = "text/html; charset=utf-8"
                payload = f"""<title>Form script</title>
                    <style>body{{margin:0;background:#003300}}
                    form{{margin:0;padding:0}}
                    button{{display:block;height:32px;width:180px;margin:0;padding:0;border:0}}
                    input{{display:none}}</style>
                    <form action=/sub/form-post method=post>
                      <input id=v name=v value=before>
                      <button id=go>GoForm</button></form>
                    <form action=/sub/form-post method=get>
                      <input id=w name=w value=stay>
                      <button id=prevent>PreventForm</button></form>
                    <form action='{a_url}/steal' method=post>
                      <button id=bad>BadForm</button></form>
                    <script>
                    var t = document.querySelector('title');
                    document.getElementById('go').addEventListener('click', function () {{
                      document.getElementById('v').value = 'caf\u00e9 & more';
                    }});
                    document.getElementById('prevent').addEventListener('click', function (e) {{
                      e.preventDefault();
                      t.textContent = 'Prevented';
                      document.body.setAttribute('style', 'background:#880000;margin:0');
                    }});
                    </script>""".encode()
            elif side == "B" and self.path == "/csp-page":
                extra_headers = [
                    ("Content-Security-Policy", "style-src 'self'; img-src 'self'")]
                media = "text/html; charset=utf-8"
                payload = f"""<title>CSP page</title>
                    <style>body{{margin:0;background:#ff0000 !important}}</style>
                    <link rel=stylesheet href=/csp.css>
                    <img class=same src=/red.ppm>
                    <img class=cross src='{a_url}/x.ppm'>
                    <div style="position:absolute;left:60px;top:20px;width:8px;height:8px;background:#ff00ff"></div>""".encode()
            elif side == "B" and self.path == "/csp.css":
                media, payload = "text/css", b"""body{background:#00ff00}
                    img.same{position:absolute;left:20px;top:20px;width:8px;height:8px}
                    img.cross{position:absolute;left:40px;top:20px;width:8px;height:8px}"""
            elif side == "B" and self.path == "/csp-script":
                hash_script = "window.__hash_ok = 1;"
                digest = base64.b64encode(
                    hashlib.sha256(hash_script.encode()).digest()).decode()
                extra_headers = [
                    ("Content-Security-Policy",
                     f"script-src 'self' 'nonce-good' 'sha256-{digest}'; "
                     "connect-src 'none'")]
                media = "text/html; charset=utf-8"
                payload = f"""<title>csp start</title>
                    <style>body{{margin:0;background:#003300}}</style>
                    <script nonce=good>document.querySelector('title').textContent='nonce ran';</script>
                    <script>{hash_script}</script>
                    <script>document.querySelector('title').textContent += ' hash=' + window.__hash_ok;</script>
                    <script src=/csp-allowed.js></script>
                    <script>document.querySelector('title').textContent += ' FAIL';</script>""".encode()
            elif side == "B" and self.path == "/csp-allowed.js":
                media, payload = "text/javascript", b"""var t = document.querySelector('title');
                    t.textContent += ' external';
                    fetch('/red.ppm').then(function () { t.textContent += ' fetch allowed'; })
                      .catch(function () { t.textContent += ' fetch blocked'; });"""
            elif side == "B" and self.path == "/cors-script":
                media = "text/html; charset=utf-8"
                payload = f"""<title>cors start</title>
                    <style>body{{margin:0;background:#003300}}</style>
                    <script>
                    Promise.all([
                      fetch('{a_url}/cors-ok').then(function (r) {{ return r.text(); }})
                        .catch(function () {{ return 'denied'; }}),
                      fetch('{a_url}/cors-no').then(function (r) {{ return r.text(); }})
                        .catch(function () {{ return 'denied'; }})
                    ]).then(function (v) {{
                      document.querySelector('title').textContent = v[0] + ' ' + v[1];
                    }});
                    </script>""".encode()
            elif side == "A" and self.path == "/cors-ok":
                extra_headers = [("Access-Control-Allow-Origin", "*")]
                media, payload = "text/plain; charset=utf-8", b"ok"
            elif side == "A" and self.path == "/cors-no":
                media, payload = "text/plain; charset=utf-8", b"no"
            elif side == "B" and self.path == "/sub/tab-next":
                media, payload = "text/html", b"<title>Isolated next</title><p>Next page</p>"
            elif side == "B" and self.path == "/sub/tab-assets.css":
                media, payload = "text/css", b"body { background: #0000ff !important }"
            elif side == "B" and self.path == "/sub/good.css":
                media, payload = "text/css", b"body{margin:0;background:#0000ff} img{width:4px;height:4px}"
            elif side == "B" and self.path == "/sub/wrong-type":
                media, payload = "text/plain", b"body{background:#00ff00}"
            elif side == "B" and self.path == "/cookie-login":
                extra_headers = [
                    ("Set-Cookie", "sid=abc; Path=/; HttpOnly"),
                    ("Set-Cookie", "sec=no; Path=/; Secure"),
                    ("Set-Cookie", "baddom=1; Domain=evil.test; Path=/"),
                ]
                media = "text/html; charset=utf-8"
                payload = b"<title>Cookie login</title><p>Logged in</p>"
            elif side == "B" and self.path.startswith("/cookie-whoami"):
                cookie = self.headers.get("Cookie", "")
                media = "text/html; charset=utf-8"
                payload = f"<title>Cookie {html_lib.escape(cookie)}</title><p>whoami</p>".encode()
            elif side == "B" and self.path == "/cookie-form":
                media = "text/html; charset=utf-8"
                payload = """<title>Cookie form</title>
                    <style>html,body{margin:0;background:#ffffff}
                    form{margin:0;padding:0}
                    button{display:block;height:32px;width:160px;margin:0;padding:0;border:0}
                    input{display:none}</style>
                    <form action=/cookie-post method=post>
                      <input type=hidden name=q value=hi>
                      <button>Post</button></form>
                    <form action=/cookie-post-redirect method=post>
                      <input type=hidden name=login value=yes>
                      <button>Login</button></form>""".encode()
            elif side == "B" and self.path == "/cookie-post":
                cookie = self.headers.get("Cookie", "")
                text = request_body.decode("utf-8", "replace")
                media = "text/html; charset=utf-8"
                payload = f"<title>CookiePosted {html_lib.escape(cookie)} body={html_lib.escape(text)}</title>".encode()
            elif side == "A" and self.path == "/cookie-cross-seen":
                extra_headers = [("Set-Cookie", "foreign=1; Path=/")]
                cookie = self.headers.get("Cookie", "")
                media = "text/html; charset=utf-8"
                payload = f"<title>CrossCookie[{html_lib.escape(cookie)}]</title>".encode()
            else:
                media, payload = "image/x-portable-pixmap", pcm
            self.send_response(status)
            for name, value in extra_headers:
                self.send_header(name, value)
            self.send_header("Content-Type", media)
            self.send_header("Content-Length", str(len(payload)))
            self.end_headers()
            self.wfile.write(payload)

    with http.server.ThreadingHTTPServer(("127.0.0.2", 0), Handler) as a, \
         http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler) as b, \
         tempfile.TemporaryDirectory() as temp:
        a.side, b.side = "A", "B"
        a_url = f"http://127.0.0.2:{a.server_port}"
        b_url = f"http://127.0.0.1:{b.server_port}"
        threads = [threading.Thread(target=s.serve_forever) for s in (a, b)]
        for thread in threads:
            thread.start()
        try:
            path = pathlib.Path(temp) / "page.png"
            subprocess.run([binary, "sandbox-render", a_url + "/start", str(path)],
                           check=True, timeout=20)
            pixel = pixel_reader(path)
            assert pixel(0, 0) == (255, 0, 0), "same-origin image did not paint"
            assert pixel(22, 22) == (255, 0, 0), "CSS background image did not load through the broker"
            assert pixel(54, 22) == (0, 255, 0), "explicit grid-column did not place the first cell"
            assert pixel(42, 22) == (255, 0, 255), "auto-placed cell did not fill the free column"
            assert pixel(42, 32) == (255, 255, 0) and pixel(54, 32) == (255, 255, 0), \
                "spanning grid row/column did not paint"
            assert pixel(100, 100) == (0, 0, 255), "stylesheet missing or wrong MIME stylesheet applied"
            assert seen == [("A", "/start"), ("B", "/sub/page"), ("B", "/sub/good.css"),
                            ("B", "/sub/wrong-type"), ("B", "/sub/red.ppm"),
                            ("B", "/sub/redirect")], seen
            print("Sandbox broker used the final document origin, applied same-origin CSS/image, "
                  "and blocked cross-origin URLs, redirects, and a wrong MIME stylesheet.", flush=True)
            seen.clear()
            csp_path = pathlib.Path(temp) / "csp.png"
            subprocess.run([binary, "sandbox-render", b_url + "/csp-page", str(csp_path)],
                           check=True, timeout=20)
            csp_pixel = pixel_reader(csp_path)
            assert csp_pixel(100, 100) == (0, 255, 0), \
                "inline style was not blocked by style-src"
            assert csp_pixel(22, 22) == (255, 0, 0), \
                "same-origin image was blocked by img-src"
            assert csp_pixel(42, 22) != (255, 0, 0), \
                "cross-origin image was allowed by img-src"
            assert csp_pixel(62, 22) != (255, 0, 255), \
                "inline style attribute was not blocked by style-src"
            assert ("B", "/csp.css") in seen and ("A", "/x.ppm") not in seen, seen
            print("CSP blocked an inline style and cross-origin image while allowing "
                  "same-origin CSS/image.", flush=True)
            seen.clear()
            subprocess.run([tab_test, a_url + "/tabs"], check=True, timeout=30)
            assert seen == [("A", "/tabs"), ("B", "/sub/tab-start"), ("B", "/sub/tab-next"),
                            ("B", "/sub/tab-start"), ("B", "/sub/tab-next"),
                            ("B", "/sub/tab-start"), ("B", "/sub/tab-assets.css")], seen
            seen.clear()
            subprocess.run([tab_test, b_url + "/sub/font-start", "--fonts"], check=True, timeout=20)
            assert seen == [("B", "/sub/font-start")], seen
            isolated_install = pathlib.Path(temp) / "without-helper" / "bin"
            isolated_install.mkdir(parents=True)
            no_helper = isolated_install / "msedge_sandbox_tab_test"
            shutil.copy2(tab_test, no_helper)
            seen.clear()
            subprocess.run([str(no_helper), a_url + "/tabs", "--expect-no-helper"],
                           check=True, timeout=20)
            assert seen == [("A", "/tabs"), ("B", "/sub/tab-start")], seen
            seen.clear()
            posts.clear()
            subprocess.run([tab_test, b_url + "/sub/form-start", "--forms-static"],
                           check=True, timeout=20)
            assert seen == [("B", "/sub/form-start"),
                            ("B", "/sub/form-multipart"),
                            ("B", "/sub/form-start"),
                            ("B", "/sub/form-result?q=hello+world&c=1"),
                            ("B", "/sub/form-start"), ("B", "/sub/form-post"),
                            ("B", "/sub/form-start")], seen
            assert [path for path, _ in posts] == ["/sub/form-multipart",
                                                   "/sub/form-post"], posts
            assert posts[0][1].startswith("--") and 'name="m"' in posts[0][1]
            assert posts[1][1] == "n=one&u=caf%C3%A9", posts[1]
            print("Static isolated forms submitted bounded same-origin multipart/GET/POST "
                  "data and rejected cross-origin submissions.", flush=True)
            seen.clear()
            posts.clear()
            subprocess.run([tab_test, b_url, "--cookies", a_url], check=True, timeout=30)
            assert seen == [("B", "/cookie-login"), ("B", "/cookie-whoami"),
                            ("B", "/cookie-redirect"),
                            ("B", "/cookie-whoami?from=redirect"),
                            ("B", "/cookie-whoami"), ("B", "/cookie-form"),
                            ("B", "/cookie-post"), ("B", "/cookie-form"),
                            ("B", "/cookie-post-redirect"),
                            ("B", "/cookie-whoami?from=post"),
                            ("B", "/cookie-cross-redirect"),
                            ("A", "/cookie-cross-seen"),
                            ("B", "/cookie-whoami")], seen
            assert posts == [("/cookie-post", "q=hi"),
                             ("/cookie-post-redirect", "login=yes")], posts
            print("Session cookies: login, host/path/Secure filtering, per-hop redirect "
                  "Set-Cookie, shared tab jar, form POST, and cross-origin isolation passed.",
                  flush=True)
            if script_tests == "1":
                seen.clear()
                cookie_headers.clear()
                subprocess.run([tab_test, b_url + "/scripted", "--scripts", a_url + "/scripted"],
                               check=True, timeout=32)
                assert seen == [("B", "/scripted"), ("B", "/scripted"),
                                ("B", "/scripted"), ("B", "/csp-script"),
                                ("B", "/csp-allowed.js"), ("B", "/cors-script"),
                                ("A", "/cors-ok"), ("A", "/cors-no"),
                                ("A", "/scripted")], seen
                assert any(path == "/scripted" and "iso=1" in value
                           for path, value in cookie_headers), cookie_headers
                seen.clear()
                subprocess.run([tab_test, b_url + "/external-start", "--external-scripts"],
                               check=True, timeout=20)
                assert seen == [("B", "/external-start"), ("B", "/scripts/page"),
                                ("B", "/external-start"), ("B", "/scripts/page"),
                                ("B", "/scripts/first.js"), ("B", "/scripts/wrong-mime.js"),
                                ("B", "/scripts/redirect.js"), ("B", "/scripts/deferred.js")], seen
                print("Script broker blocked cross-origin, file/data, and redirected scripts; "
                      "async, integrity-tagged, and import map jobs were not fetched.", flush=True)
                seen.clear()
                subprocess.run([tab_test, b_url + "/modules/page", "--modules"], check=True, timeout=20)
                assert seen == [("B", "/modules/page"), ("B", "/modules/entry.js"),
                                ("B", "/modules/parts/theme.js"), ("B", "/modules/number.js"),
                                ("B", "/modules/not-js.js")], seen
                print("Module broker denied cross-origin imports and wrong MIME and reused evaluated dependencies.")
                seen.clear()
                subprocess.run([tab_test, b_url + "/sub/fetch-start", "--fetch"],
                               check=True, timeout=20)
                assert seen == [("B", "/sub/fetch-start"), ("B", "/sub/fetch-start"),
                                ("B", "/sub/fetch-data.json"), ("B", "/sub/fetch-text"),
                                ("B", "/sub/fetch-missing"), ("B", "/sub/fetch-redirect"),
                                ("A", "/must-not-fetch"),
                                ("B", "/sub/fetch-after-click")], seen
                print("Fetch broker served same-origin JSON/text/404 and denied cross-origin, "
                      "redirect, and POST requests; click-handler fetch repainted.")
                seen.clear()
                posts.clear()
                subprocess.run([tab_test, b_url + "/sub/form-script", "--forms-script"],
                               check=True, timeout=24)
                assert seen == [("B", "/sub/form-script"), ("B", "/sub/form-post"),
                                ("B", "/sub/form-script")], seen
                assert posts == [("/sub/form-post", "v=caf%C3%A9+%26+more")], posts
                print("Scripted isolated form: click handler mutation was encoded in a bounded POST, "
                      "preventDefault cancelled navigation, and cross-origin submission was blocked.",
                      flush=True)
        finally:
            for server in (a, b):
                server.shutdown()
            for thread in threads:
                thread.join()


if __name__ == "__main__":
    main(*sys.argv[1:])
