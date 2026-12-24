"""Starts the server and checks how it answers. Run with: make test"""
import os, shutil, socket, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SERVER = os.environ.get("SERVER", os.path.join(ROOT, "server"))
failed = 0


def ask(raw):
    s = socket.create_connection(("localhost", 6969), 5)
    s.settimeout(8)
    s.sendall(raw)
    data = b""
    while True:
        part = s.recv(65536)
        if not part:
            break
        data += part
    s.close()
    head, _, body = data.partition(b"\r\n\r\n")
    return head.decode(), body


def get(path):
    return ask(f"GET {path} HTTP/1.1\r\nHost: localhost\r\n\r\n".encode())


def check(name, ok):
    global failed
    print(("pass  " if ok else "FAIL  ") + name)
    failed += not ok


def start(folder):
    p = subprocess.Popen([SERVER], cwd=folder, stdout=subprocess.DEVNULL)
    time.sleep(0.7)
    return p


work = tempfile.mkdtemp()
for d in ("templates", "static"):
    shutil.copytree(os.path.join(ROOT, d), os.path.join(work, d))
big = b"<p>" + b"x" * 300000 + b"</p>"
with open(os.path.join(work, "templates", "about.html"), "wb") as f:
    f.write(big)

server = start(work)
try:
    head, _ = get("/")
    check("home page returns 200", head.startswith("HTTP/1.1 200"))
    head, _ = get("/missing")
    check("missing page returns 404", head.startswith("HTTP/1.1 404"))
    head, _ = get("/static/index.css")
    check("stylesheet is sent as CSS", "text/css" in head)
    head, body = get("/about")
    check("a 300 KB page arrives whole", body == big and f"Content-Length: {len(big)}" in head)
    head, _ = ask(b"\r\n")
    check("an empty request returns 400", head.startswith("HTTP/1.1 400"))
    s = socket.create_connection(("localhost", 6969)); s.close()
    for _ in range(20):
        s = socket.create_connection(("localhost", 6969)); s.sendall(b"GET /about HTTP/1.1\r\n\r\n"); s.close()
    time.sleep(0.5)
    check("still running after clients hang up", server.poll() is None and get("/")[0].startswith("HTTP/1.1 200"))
    with ThreadPoolExecutor(20) as pool:
        answers = list(pool.map(lambda _: get("/")[0][:12], range(200)))
    check("200 requests from 20 clients all answered", answers == ["HTTP/1.1 200"] * 200)
    server.terminate(); server.wait()
    server = start(work)
    check("restarts straight away on the same port", get("/")[0].startswith("HTTP/1.1 200"))
finally:
    server.terminate(); server.wait()
    shutil.rmtree(work)
sys.exit(1 if failed else 0)
