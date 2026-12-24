# HTTP Server

A small web server written in C with POSIX sockets and threads. It serves two pages and a stylesheet, and uses a fixed pool of worker threads to answer requests.

> **Status: in progress.** Good for learning, not for real traffic. Known limits are listed below.

![HTTP server](project.png)

## How it works

```
accept() in main  ->  queue of clients  ->  4 worker threads  ->  read, find route, reply, close
```

- The main thread accepts connections and adds them to a queue.
- Workers sleep on a condition variable and wake when a client arrives. A mutex protects the queue.
- Routes are kept in a binary search tree, ordered by path.

| File | Holds |
| --- | --- |
| `src/main.c` | Thread pool, request parsing and replies |
| `src/HTTP_Server.c` | Socket setup |
| `src/Routes.c` | Route tree |
| `src/queue.c` | Client queue |
| `src/Response.c` | Reads files from disk |

## Run it

You need Linux or macOS, `gcc` and `make`.

```bash
make clean
make
./server          # http://localhost:6969
```

Try `/`, `/about` and any other path to see the "not found" page.

## Known limits

- Every reply is sent with status 200 and an HTML content type
- Only small pages are supported
- No keep-alive, timeouts or HTTPS

## Next

- Correct status codes and content types
- Serve any folder safely
- Tests and a measured load test

## Learn from it

[docs/TUTORIAL.md](docs/TUTORIAL.md) explains each step of building the server, from creating a socket to adding threads.
