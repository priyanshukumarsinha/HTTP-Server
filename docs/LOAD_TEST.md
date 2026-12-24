# Load test

Measured on 24 December 2026 with [wrk](https://github.com/wg/wrk).

**Machine:** a cloud computer with 2 cores (Intel Xeon, 2.1 GHz), 7 GB of memory and Linux 6.18. The server and wrk ran on the same machine and shared the two cores, so nothing here includes a real network.

**Setup:** 4 worker threads, a 1,000 byte page, the log off (`-q`) and a new connection for every request. Each line is the middle of three runs of 10 seconds.

| Clients at once | Requests a second | Half answered within | 99% answered within | Errors |
| --- | --- | --- | --- | --- |
| 10 | 27,700 | 0.13 ms | 0.90 ms | none |
| 100 | 25,700 | 1.2 ms | 3.9 ms | none |
| 500 | 24,400 | 6.1 ms | 19.7 ms | none |
| 1,000 | 26,100 | 10.6 ms | 36.2 ms | none |

- **Memory:** 2.4 MB during the test
- **A 100 KB file, 100 clients:** 16,200 requests a second
- **16 threads instead of 4:** slower, at 22,200 requests a second with 100 clients. With two cores, extra threads only add switching.
- **More than about 1,000 clients:** the server keeps answering, but once 1,024 clients are waiting it tells the rest to come back later (503). With 2,000 clients, about half of the answers were 503.

## Run it yourself

```bash
make
mkdir -p /tmp/site && head -c 1000 /dev/zero | tr '\0' 'a' > /tmp/site/page.html
./server -q -p 7300 /tmp/site &
wrk -t1 -c100 -d10s --latency http://127.0.0.1:7300/page.html
```

Your numbers will differ with your machine.
