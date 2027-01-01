#!/usr/bin/env python3
"""End-to-end tests for webserv: starts the real server with a dedicated
config and exercises it over raw sockets (status line, headers, body,
keep-alive). Run from the repo root after `make`:

    python3 tests/test_e2e_server.py
"""

import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time

WEBSERV = os.path.join(os.path.dirname(__file__), "..", "webserv")

passed = 0
failed = 0


def report(ok, description, detail=""):
    global passed, failed
    tag = "[OK]  " if ok else "[ECHEC]"
    line = f"{tag} {description}"
    if not ok and detail:
        line += f" ({detail})"
    print(line)
    if ok:
        passed += 1
    else:
        failed += 1


class RawClient:
    """Minimal HTTP/1.1 client over a raw socket with keep-alive support."""

    def __init__(self, host, port, timeout=3):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.buffer = b""

    def request(self, method, target, headers=None, body=b""):
        lines = [f"{method} {target} HTTP/1.1", "Host: localhost"]
        hdrs = dict(headers or {})
        if body and "Content-Length" not in hdrs:
            hdrs["Content-Length"] = str(len(body))
        lines += [f"{k}: {v}" for k, v in hdrs.items()]
        raw = ("\r\n".join(lines) + "\r\n\r\n").encode() + body
        self.sock.sendall(raw)
        return self._read_response()

    def _read_response(self):
        # header block, terminated by CRLFCRLF
        while b"\r\n\r\n" not in self.buffer:
            chunk = self.sock.recv(65536)
            if not chunk:
                raise ConnectionError("server closed connection during headers")
            self.buffer += chunk
        head, self.buffer = self.buffer.split(b"\r\n\r\n", 1)

        lines = head.decode("iso-8859-1").split("\r\n")
        version, status, _ = lines[0].split(" ", 2)
        status_code = int(status)
        response_headers = {}
        for line in lines[1:]:
            key, _, value = line.partition(": ")
            response_headers[key.lower()] = value

        # 1xx, 204 and 304 responses never carry a body, even without
        # Content-Length (and the connection may be kept alive)
        if 100 <= status_code < 200 or status_code in (204, 304):
            return status_code, response_headers, b""

        length = response_headers.get("content-length")
        if length is not None:
            length = int(length)
            while len(self.buffer) < length:
                chunk = self.sock.recv(65536)
                if not chunk:
                    raise ConnectionError("server closed connection during body")
                self.buffer += chunk
            body, self.buffer = self.buffer[:length], self.buffer[length:]
        elif response_headers.get("transfer-encoding", "").lower() == "chunked":
            body = self._read_chunked()
        else:
            # close-delimited body (Connection: close)
            chunks = [self.buffer]
            self.buffer = b""
            while True:
                chunk = self.sock.recv(65536)
                if not chunk:
                    break
                chunks.append(chunk)
            body = b"".join(chunks)

        return status_code, response_headers, body

    def _read_chunked(self):
        body = b""
        while True:
            while b"\r\n" not in self.buffer:
                self.buffer += self.sock.recv(65536)
            size_line, self.buffer = self.buffer.split(b"\r\n", 1)
            size = int(size_line.split(b";")[0], 16)
            if size == 0:
                while b"\r\n\r\n" not in self.buffer:
                    self.buffer += self.sock.recv(65536)
                _, self.buffer = self.buffer.split(b"\r\n\r\n", 1)
                return body
            while len(self.buffer) < size + 2:
                self.buffer += self.sock.recv(65536)
            body += self.buffer[:size]
            self.buffer = self.buffer[size + 2:]

    def close(self):
        self.sock.close()


def wait_for_server(port, timeout=5):
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            with socket.create_connection(("127.0.0.1", port), timeout=0.5):
                return True
        except OSError:
            time.sleep(0.05)
    return False


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def build_tree(root, server_error_page):
    www = os.path.join(root, "www")
    os.makedirs(os.path.join(www, "errors"))
    os.makedirs(os.path.join(www, "auto", "sub"))
    os.makedirs(os.path.join(www, "noauto"))
    os.makedirs(os.path.join(root, "srv"))

    with open(os.path.join(www, "index.html"), "w") as f:
        f.write("<h1>accueil</h1>")
    with open(os.path.join(www, "page.html"), "w") as f:
        f.write("<p>contenu de page</p>")
    with open(os.path.join(www, "style.css"), "w") as f:
        f.write("body { color: black; }")
    with open(os.path.join(www, "data.blob"), "w") as f:
        f.write("extension inconnue")
    with open(os.path.join(www, "deleteme.txt"), "w") as f:
        f.write("a supprimer")

    cgi_dir = os.path.join(www, "cgi-bin")
    os.makedirs(cgi_dir)
    cgi_script = ("import sys\n"
        "sys.stdout.write('Content-Type: text/plain\\r\\n\\r\\nHello CGI')\n")
    with open(os.path.join(cgi_dir, "hello.py"), "w") as f:
        f.write(cgi_script)
    with open(os.path.join(cgi_dir, "hello.bla"), "w") as f:
        f.write(cgi_script)
    with open(os.path.join(www, "errors", "404.html"), "w") as f:
        f.write("<h1>404 location</h1>")
    with open(os.path.join(www, "auto", "fichier.txt"), "w") as f:
        f.write("fichier dans le listing")
    with open(os.path.join(www, "auto", "sub", "inner.txt"), "w") as f:
        f.write("interieur")
    with open(server_error_page, "w") as f:
        f.write("<h1>404 serveur</h1>")


def write_config(path, port, root, server_error_page):
    www = os.path.join(root, "www")
    srv = os.path.join(root, "srv")
    config = f"""server
{{
	listen					{port};
	server_name				localhost;
	error_page				404 {server_error_page};

	location /
	{{
		root				{www};
		index				index.html;
		autoindex			on;
		allow_methods		GET POST DELETE;
		error_page			404 /errors/404.html;
		cgi					.py /usr/bin/python3;
		cgi					.bla /usr/bin/python3;
	}}

	location /noauto/
	{{
		root				{www};
		allow_methods		GET;
	}}

	location /redirect
	{{
		return				301 /target;
	}}

	location /srv/
	{{
		root				{srv};
		allow_methods		GET;
	}}
}}
"""
    with open(path, "w") as f:
        f.write(config)


def run_tests(port, www):
    # --- static file serving ---
    status, headers, body = RawClient("127.0.0.1", port).request("GET", "/page.html")
    report(status == 200 and body == b"<p>contenu de page</p>"
        and headers.get("content-length") == str(len(body)),
        "200 : GET /page.html sert le fichier avec Content-Length",
        f"status={status} body={body!r}")

    # --- Content-Type from file extension ---
    _, headers, _ = RawClient("127.0.0.1", port).request("GET", "/page.html")
    report(headers.get("content-type") == "text/html",
        "Content-Type : .html servi en text/html",
        f"content-type={headers.get('content-type')!r}")

    _, headers, _ = RawClient("127.0.0.1", port).request("GET", "/style.css")
    report(headers.get("content-type") == "text/css",
        "Content-Type : .css servi en text/css",
        f"content-type={headers.get('content-type')!r}")

    _, headers, _ = RawClient("127.0.0.1", port).request("GET", "/auto/fichier.txt")
    report(headers.get("content-type") == "text/plain",
        "Content-Type : .txt servi en text/plain",
        f"content-type={headers.get('content-type')!r}")

    _, headers, _ = RawClient("127.0.0.1", port).request("GET", "/data.blob")
    report(headers.get("content-type") == "application/octet-stream",
        "Content-Type : extension inconnue en application/octet-stream",
        f"content-type={headers.get('content-type')!r}")

    # --- Content-Type on configured error page (FileBody) ---
    _, headers, _ = RawClient("127.0.0.1", port).request("GET", "/missing.html")
    report(headers.get("content-type") == "text/html",
        "Content-Type : error_page .html servie en text/html",
        f"content-type={headers.get('content-type')!r}")

    # --- Content-Type of the default HTML error page (PlainBody) ---
    status, headers, body = RawClient("127.0.0.1", port).request("GET", "/noauto/")
    report(status == 403 and headers.get("content-type") == "text/html"
        and b"403" in body,
        "Content-Type : page d'erreur par défaut servie en text/html",
        f"status={status} content-type={headers.get('content-type')!r}")

    # --- index on directory ---
    status, headers, body = RawClient("127.0.0.1", port).request("GET", "/")
    report(status == 200 and body == b"<h1>accueil</h1>",
        "200 : GET / sert le fichier index", f"status={status}")

    # --- auto_index listing ---
    client = RawClient("127.0.0.1", port)
    status, headers, body = client.request("GET", "/auto/")
    report(status == 200 and b"fichier.txt" in body and b"sub/" in body,
        "200 : auto_index liste le contenu du répertoire", f"status={status}")
    report(headers.get("content-type") == "text/html",
        "Content-Type : listing auto_index servi en text/html",
        f"content-type={headers.get('content-type')!r}")
    client.close()

    # --- 403: no index, no auto_index ---
    status, _, _ = RawClient("127.0.0.1", port).request("GET", "/noauto/")
    report(status == 403, "403 : répertoire sans index ni auto_index", f"status={status}")

    # --- 404 with location-level error page ---
    status, headers, body = RawClient("127.0.0.1", port).request("GET", "/missing.html")
    report(status == 404 and body == b"<h1>404 location</h1>",
        "404 : error_page de la location servie", f"status={status} body={body!r}")

    # --- 404 with server-level error page (location without error_page) ---
    status, headers, body = RawClient("127.0.0.1", port).request("GET", "/srv/missing")
    report(status == 404 and body == b"<h1>404 serveur</h1>",
        "404 : error_page du serveur en fallback", f"status={status} body={body!r}")

    # --- 403 on path escaping root ---
    status, _, _ = RawClient("127.0.0.1", port).request("GET", "/../secret")
    report(status == 403, "403 : chemin sortant du root (../)", f"status={status}")

    # --- 405 with Allow header ---
    status, headers, _ = RawClient("127.0.0.1", port).request("POST", "/noauto/")
    report(status == 405 and "allow" in headers,
        "405 : méthode non autorisée avec header Allow", f"status={status}")

    # --- 301 redirect with Location and explicit framing ---
    status, headers, body = RawClient("127.0.0.1", port).request("GET", "/redirect")
    report(status == 301 and headers.get("location") == "/target"
        and headers.get("content-length") == "0",
        "301 : redirect avec Location et Content-Length: 0",
        f"status={status} location={headers.get('location')}")

    # --- redirect has priority over method check (nginx behaviour) ---
    status, headers, _ = RawClient("127.0.0.1", port).request("DELETE", "/redirect")
    report(status == 301 and headers.get("location") == "/target",
        "301 : la redirection prime sur le 405 (comportement nginx)",
        f"status={status}")

    # --- keep-alive: two requests on one connection ---
    client = RawClient("127.0.0.1", port)
    s1, _, _ = client.request("GET", "/page.html")
    s2, _, _ = client.request("GET", "/noauto/")
    client.close()
    report(s1 == 200 and s2 == 403,
        "keep-alive : deux requêtes sur la même connexion", f"{s1} puis {s2}")

    # --- error closes the connection ---
    client = RawClient("127.0.0.1", port)
    status, headers, _ = client.request("GET", "/missing.html")
    try:
        client.sock.settimeout(2)
        eof = client.sock.recv(1) == b""
    except OSError:
        eof = False
    report(status == 404 and headers.get("connection") == "close" and eof,
        "erreur : Connection: close puis fin de connexion", f"status={status}")

    # --- DELETE: 204 with no body framing headers, file actually removed ---
    target = os.path.join(www, "deleteme.txt")
    status, headers, body = RawClient("127.0.0.1", port).request("DELETE", "/deleteme.txt")
    report(status == 204 and body == b""
        and "content-length" not in headers
        and "content-type" not in headers
        and not os.path.exists(target),
        "204 : DELETE sans Content-Length/Content-Type, fichier supprimé",
        f"status={status} headers={headers}")

    # --- DELETE: 404 on missing target ---
    status, _, _ = RawClient("127.0.0.1", port).request("DELETE", "/deleteme.txt")
    report(status == 404, "404 : DELETE sur cible déjà supprimée", f"status={status}")

    # --- CGI (skipped when the interpreter is unavailable) ---
    if os.path.isfile("/usr/bin/python3"):
        status, headers, body = RawClient("127.0.0.1", port).request(
            "GET", "/cgi-bin/hello.py")
        report(status == 200 and body == b"Hello CGI"
            and headers.get("content-type") == "text/plain",
            "200 : script CGI exécuté avec son Content-Type",
            f"status={status} body={body!r} content-type={headers.get('content-type')!r}")

        status, headers, body = RawClient("127.0.0.1", port).request(
            "GET", "/cgi-bin/hello.bla")
        report(status == 200 and body == b"Hello CGI",
            "200 : extension CGI custom (.bla) joignable via la map cgis",
            f"status={status}")

        status, _, _ = RawClient("127.0.0.1", port).request(
            "GET", "/cgi-bin/missing.py")
        report(status == 404, "404 : script CGI inexistant", f"status={status}")
    else:
        print("[SKIP] tests CGI (/usr/bin/python3 introuvable)")


def main():
    webserv = os.path.abspath(WEBSERV)
    if not os.path.isfile(webserv):
        print(f"[ECHEC] binaire {webserv} introuvable (lancez `make` d'abord)")
        return 1

    root = tempfile.mkdtemp(prefix="webserv_e2e_")
    server_error_page = os.path.join(root, "srv_404.html")
    port = free_port()
    config_path = os.path.join(root, "test.conf")

    build_tree(root, server_error_page)
    write_config(config_path, port, root, server_error_page)

    server = subprocess.Popen([webserv, config_path],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    try:
        if not wait_for_server(port):
            print("[ECHEC] le serveur ne démarre pas sur le port", port)
            output = server.stdout.read().decode(errors="replace") if server.stdout else ""
            if output:
                print(output)
            return 1

        run_tests(port, os.path.join(root, "www"))
    finally:
        server.terminate()
        try:
            server.wait(timeout=3)
        except subprocess.TimeoutExpired:
            server.kill()

    print(f"\nRésumé : {passed} réussis, {failed} échoués.")
    shutil.rmtree(root, ignore_errors=True)
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
