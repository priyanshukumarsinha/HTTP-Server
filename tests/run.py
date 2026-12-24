"""Starts the server and checks how it answers. Run with: make test"""
import os
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SERVER = os.environ.get("SERVER", str(ROOT / "server"))
PORT = 7171
failed = 0


def connect(port=PORT):
    s = socket.create_connection(("127.0.0.1", port), 5)
    s.settimeout(15)
    return s


def read_all(s):
    data = b""
    while part := s.recv(1 << 20):
        data += part
    s.close()
    head, _, body = data.partition(b"\r\n\r\n")
    return head.decode(), body


def ask(raw, port=PORT):
    s = connect(port)
    s.sendall(raw)
    return read_all(s)


def get(path, method="GET", port=PORT):
    return ask(f"{method} {path} HTTP/1.1\r\nHost: localhost\r\n\r\n".encode(), port)


def status(path, method="GET"):
    return int(get(path, method)[0].split()[1])


def check(name, is_right, detail=""):
    global failed
    print(("ok    " if is_right else "FAIL  ") + name)
    if not is_right:
        failed += 1
        print("      ", detail)


def start(*options, cwd=ROOT, port=PORT):
    # The log goes to a file. In a pipe that nobody reads, it would fill up and make the server wait
    log = tempfile.TemporaryFile("w+")
    process = subprocess.Popen([SERVER, "-p", str(port), *options], cwd=cwd, stdout=log, stderr=subprocess.STDOUT, text=True)
    process.log = log
    for _ in range(100):
        try:
            socket.create_connection(("127.0.0.1", port), 1).close()
            return process
        except OSError:
            time.sleep(0.05)
    raise SystemExit("The server did not start: " + read_log(process))


def read_log(process):
    process.log.seek(0)
    return process.log.read()


def stop(process):
    process.send_signal(signal.SIGINT)
    process.wait(timeout=30)


# The sample pages, chosen by the route tree
server = start()
check("home page returns 200", status("/") == 200)
check("about page returns 200", status("/about") == 200)
check("missing page returns 404 with the sample page", get("/missing")[0].startswith("HTTP/1.1 404") and b"Not Found" in get("/missing")[1])
check("stylesheet is sent as CSS", "text/css" in get("/static/index.css")[0])
check("a missing stylesheet returns 404", status("/static/nope.css") == 404)
stop(server)

# A folder of its own, with a secret beside it
work = Path(tempfile.mkdtemp())
site = work / "site"
(site / "photos").mkdir(parents=True)
(site / "empty").mkdir()
(work / "secret.txt").write_text("SECRET")
(work / "site-private").mkdir()
(work / "site-private" / "file.txt").write_text("SECRET")
(site / "index.html").write_text("<h1>Home</h1>")
(site / "photos" / "index.html").write_text("photos")
(site / "a b é.txt").write_text("space")
(site / ".env").write_text("SECRET")
(site / "data.bin").write_bytes(os.urandom(20_000_000))
(site / "link.txt").symlink_to(work / "secret.txt")
(site / "good-link.txt").symlink_to(site / "index.html")
os.mkfifo(site / "pipe")

server = start("-t", "4", str(site))
try:
    check("a folder's index.html is the home page", get("/")[1] == b"<h1>Home</h1>")
    check("the part after ? is ignored", status("/?a=1") == 200)
    check("names with spaces and accents work", get("/a%20b%20%C3%A9.txt")[1] == b"space")
    head, body = get("/data.bin")
    check("a 20 MB file arrives whole", body == (site / "data.bin").read_bytes() and "Content-Length: 20000000" in head)
    head, body = get("/", "HEAD")
    check("HEAD sends the length but no page", "Content-Length: 13" in head and body == b"")
    check("POST is refused with 405", status("/", "POST") == 405 and "Allow: GET, HEAD" in get("/", "POST")[0])
    check("a folder without / is redirected", "Location: /photos/\r\n" in get("/photos")[0] and status("/photos") == 301)
    check("a redirect never leaves the site", "Location: /photos/\r\n" in get("//photos")[0])
    check("a folder without index.html is not listed", status("/empty/") == 404)
    check("a link inside the folder works", status("/good-link.txt") == 200)
    check("a named pipe does not hang it", status("/pipe") == 404)

    attacks = ["/../secret.txt", "/photos/../../secret.txt", "/%2e%2e/secret.txt", "/..%2fsecret.txt", "/%2e%2e%2fsecret.txt",
               "/./../secret.txt", "//../secret.txt", "/link.txt", "/.env", "/%2eenv", "/../site-private/file.txt", "/photos/..%2f..%2fsecret.txt",
               "/%2e./secret.txt", "/index.html%00.txt", "/..\\secret.txt", "/" + "../" * 50 + "etc/passwd", "/%252e%252e/secret.txt", "../secret.txt", "secret.txt"]
    answers = {path: get(path) for path in attacks}
    leaks = [path for path, (head, body) in answers.items() if b"SECRET" in body or b"root:" in body or " 200 " in head]
    check(f"{len(attacks)} ways to reach private files all fail", leaks == [], leaks)

    broken = {b"\r\n\r\n": 400, b"GET\r\n\r\n": 400, b"GET /\r\n\r\n": 400, b"GET / FTP/1.1\r\n\r\n": 400, b"GET /%zz HTTP/1.1\r\n\r\n": 400,
              b"GET /%0d%0aX: y HTTP/1.1\r\n\r\n": 400, b"GET /\0 HTTP/1.1\r\n\r\n": 400, b"GET /" + b"a" * 3000 + b" HTTP/1.1\r\n\r\n": 414,
              b"GET / HTTP/1.1\r\nX: " + b"a" * 20000 + b"\r\n\r\n": 431}
    answers = {raw[:30]: (int(ask(raw)[0].split()[1]), expected) for raw, expected in broken.items()}
    check("broken requests get the right error", all(a == b for a, b in answers.values()), answers)

    s = connect()
    for piece in (b"GET /pho", b"tos/ HTTP/1.1\r\nHo", b"st: x\r\n\r", b"\n"):
        s.sendall(piece)
        time.sleep(0.1)
    check("a request in four pieces is put together", read_all(s)[1] == b"photos")

    slow = [connect() for _ in range(4)]
    began = time.time()
    is_answered = status("/") == 200
    waited = time.time() - began
    check("four silent clients cannot block it for more than 6 seconds", is_answered and waited < 6, waited)
    check("a silent client is told that it took too long", all(read_all(s)[0].startswith("HTTP/1.1 408") for s in slow))

    for _ in range(50):
        s = connect()
        s.sendall(b"GET /data.bin HTTP/1.1\r\n\r\n")
        s.close()
    check("still running after 50 clients hang up in the middle", status("/") == 200)
    with ThreadPoolExecutor(50) as pool:
        answers = list(pool.map(lambda _: get("/")[1], range(2000)))
    check("2,000 requests from 50 clients are all answered", answers == [b"<h1>Home</h1>"] * 2000)

    ask(b"GET /\x1b[31mred HTTP/1.1\r\n\r\n")
    second = subprocess.run([SERVER, "-p", str(PORT), str(site)], capture_output=True, text=True, timeout=5)
    check("a busy port gives a clear message", second.returncode == 1 and "Could not use the port" in second.stderr, second.stderr)

    # Ask for a large file, stop the server, and only then read the answer
    s = connect()
    s.sendall(b"GET /data.bin HTTP/1.1\r\n\r\n")
    time.sleep(0.2)
    server.send_signal(signal.SIGTERM)
    body = read_all(s)[1]
    server.wait(timeout=30)
    output = read_log(server)
    check("stopping lets a download finish", len(body) == 20_000_000 and server.returncode == 0, (len(body), server.returncode))
    check("the log shows each request and no control characters", "127.0.0.1 GET /photos/ 200" in output and "\x1b" not in output)

    server = start(str(site))
    check("it restarts straight away on the same port", status("/") == 200)
finally:
    if server.poll() is None:
        stop(server)
    shutil.rmtree(work)

for options, message in ((["-p", "0"], "The port must be"), (["-t", "abc"], "Threads must be"), (["/no/such/folder"], "Could not open the folder")):
    result = subprocess.run([SERVER, *options], cwd=ROOT, capture_output=True, text=True, timeout=5)
    check(f"wrong option {options[0]} is explained", result.returncode == 1 and message in result.stderr, result.stderr)

print("\nAll checks passed." if not failed else f"\n{failed} check(s) failed.")
sys.exit(1 if failed else 0)
