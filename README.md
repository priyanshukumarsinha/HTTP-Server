# HTTP Server

A small web server written in C with sockets and threads, and no libraries. It serves the files in any folder.

![HTTP server](project.png)

## Run it

You need Linux or macOS, `make` and a C compiler.

```bash
make
./server                     # the sample pages, at http://localhost:6969
./server -p 8080 ~/my-site   # your own folder
```

| Option | Meaning |
| --- | --- |
| `-p PORT` | Port to use (6969) |
| `-t THREADS` | Clients answered at the same time (4) |
| `-a` | Accept other computers too, not only this one |
| `-q` | Do not print each request |

Or with Docker:

```bash
docker build -t http-server .
docker run -p 6969:6969 http-server
docker run -p 6969:6969 -v ~/my-site:/site:ro http-server /site
```

## What it does

- Sends files with the right type, a part at a time, so a large file needs little memory
- Refuses any path that leads out of the folder, including through links, and hides names that start with a dot
- Answers with the right status: 200, 301, 400, 404, 405, 408, 414, 431 or 503
- Drops silent clients after five seconds
- Finishes the downloads in progress before it stops

## How it works

```
main: accept  ->  queue of clients  ->  4 workers: read, find the file, answer, close
```

- `main` accepts connections and adds them to a queue.
- Workers sleep on a condition variable and wake when a client arrives. A mutex protects the queue.
- If 1,024 clients are already waiting, the next one is told to come back later.

| File | Holds |
| --- | --- |
| `src/main.c` | Options, thread pool, queue handling, log and shutdown |
| `src/Request.c` | Reads a request and checks its path |
| `src/Files.c` | Finds a file inside the folder, and its type |
| `src/Response.c` | Sends text and files |
| `src/Routes.c` | Route tree for the sample pages, ordered by path |
| `src/HTTP_Server.c`, `src/queue.c` | Socket setup and the client queue |

## Tests and speed

`make test` runs 35 checks, such as 19 ways to reach private files, broken requests, silent clients and 2,000 requests from 50 clients. They also run after every push on Linux and macOS, and again with tools that look for memory and threading mistakes.

With 1,000 clients at once on a 2-core machine, it answered about 26,000 requests a second with no errors. [docs/LOAD_TEST.md](docs/LOAD_TEST.md) has the setup and all the numbers.

## Limits

- One request for each connection. There is no keep-alive, HTTPS or HTTP/2, so put it behind a server such as nginx for real use.
- A few silent clients can keep every worker busy for up to five seconds.
- It does not list folders, resume downloads or run code.

## Learn from it

[docs/TUTORIAL.md](docs/TUTORIAL.md) explains each step of building a server like this, from creating a socket to adding threads.
