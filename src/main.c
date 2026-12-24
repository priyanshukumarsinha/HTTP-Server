#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "Files.h"
#include "HTTP_Server.h"
#include "Request.h"
#include "Response.h"
#include "Routes.h"
#include "queue.h"

#define DEFAULT_PORT 6969
#define DEFAULT_THREADS 4
#define MAX_THREADS 256
// Clients that may wait for a free worker. Any more are told to come back later
#define MAX_WAITING 1024

// What to serve: either a whole folder, or the sample pages chosen by the route tree
typedef struct Site {
    char pages[PATH_MAX];
    char styles[PATH_MAX];
    struct Route *routes; // NULL when serving a folder
} Site;

typedef struct Client {
    int socket;
    char address[INET_ADDRSTRLEN];
} Client;

static Site site;
static int is_quiet = 0;

// The queue is shared, so it is only touched while holding queue_mutex
static Queue task_queue;
static int is_stopping = 0;
static pthread_mutex_t queue_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t queue_cond = PTHREAD_COND_INITIALIZER;

// Ctrl+C writes one byte here, which wakes main() up
static int stop_pipe[2];

static void ask_to_stop(int signal_number) {
    (void)signal_number;
    int saved = errno;
    if (write(stop_pipe[1], "x", 1) < 0) { /* already stopping */ }
    errno = saved;
}

static int find_file(const char *path, off_t *size, const char **type) {
    if (site.routes == NULL) {
        return open_file(site.pages, path, size, type);
    }
    if (strncmp(path, "/static/", 8) == 0) {
        return open_file(site.styles, path + 7, size, type);
    }
    struct Route *route = search(site.routes, (char *)path);
    if (route == NULL) {
        return FILE_NOT_FOUND;
    }
    char page[MAX_PATH];
    snprintf(page, sizeof(page), "/%s", route->value);
    return open_file(site.pages, page, size, type);
}

// Sends the browser from /photos to /photos/, so that links inside the page work
static void send_redirect(int client_socket, const char *path, int with_body) {
    char header[MAX_PATH + 32] = "Location: ";
    size_t length = strlen(header);
    for (const char *c = path; *c != '\0'; c++) {
        int is_plain = isalnum((unsigned char)*c) || strchr("/-_.~", *c) != NULL;
        if (length + 8 >= sizeof(header)) {
            send_text(client_socket, 414, NULL, with_body);
            return;
        }
        length += (size_t)snprintf(header + length, sizeof(header) - length, is_plain ? "%c" : "%%%02X", (unsigned char)*c);
    }
    snprintf(header + length, sizeof(header) - length, "/\r\n");
    send_text(client_socket, 301, header, with_body);
}

static int answer(int client_socket, const Request *request) {
    int with_body = strcmp(request->method, "HEAD") != 0;
    if (with_body && strcmp(request->method, "GET") != 0) {
        send_text(client_socket, 405, "Allow: GET, HEAD\r\n", 1);
        return 405;
    }

    off_t size = 0;
    const char *type = NULL;
    int status = 200;
    int file = find_file(request->path, &size, &type);
    if (file == FILE_IS_FOLDER) {
        send_redirect(client_socket, request->path, with_body);
        return 301;
    }
    if (file < 0) {
        status = 404;
        file = open_file(site.pages, "/404.html", &size, &type);
    }
    if (file < 0) {
        send_text(client_socket, 404, NULL, with_body);
        return 404;
    }
    send_file(client_socket, status, type, file, size, with_body);
    close(file);
    return status;
}

static void write_log(const char *address, const Request *request, int status, double milliseconds) {
    if (is_quiet) return;
    char when[32];
    time_t now = time(NULL);
    struct tm local;
    strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", localtime_r(&now, &local));

    // Only plain characters are written, so a request cannot fake a log line
    char path[MAX_PATH];
    size_t i = 0;
    for (; request->path[i] != '\0'; i++) path[i] = isprint((unsigned char)request->path[i]) ? request->path[i] : '?';
    path[i] = '\0';
    printf("%s %s %s %s %d %.1f ms\n", when, address, request->method, path, status, milliseconds);
}

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1000 + (double)t.tv_nsec / 1e6;
}

// Returns the status that was sent, or -1 if the client went away
static int handle_client(const Client *client) {
    double started = now_ms();
    // A client that stops reading may hold a worker for ten seconds at most
    struct timeval timeout = { .tv_sec = 10, .tv_usec = 0 };
    setsockopt(client->socket, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

    Request request = { .method = "-", .path = "-" };
    int status = read_request(client->socket, &request);
    if (status < 0) return -1;
    if (status > 0) {
        snprintf(request.path, sizeof(request.path), "-");
        send_text(client->socket, status, NULL, 1);
    } else {
        status = answer(client->socket, &request);
    }
    write_log(client->address, &request, status, now_ms() - started);
    return status;
}

// A refused request may still have bytes on the way. Closing before they are read
// would reset the connection, and the client would never see the answer
static void finish_reading(int client_socket) {
    shutdown(client_socket, SHUT_WR);
    struct timeval timeout = { .tv_sec = 0, .tv_usec = 200000 };
    setsockopt(client_socket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    char rest[4096];
    for (int i = 0; i < 16 && recv(client_socket, rest, sizeof(rest), 0) > 0; i++) { }
}

// Worker thread function
static void *worker_thread(void *arg) {
    (void)arg;
    while (1) {
        pthread_mutex_lock(&queue_mutex);
        // Sleep until there is a client, or until the server stops
        while (is_queue_empty(&task_queue) && !is_stopping) {
            pthread_cond_wait(&queue_cond, &queue_mutex);
        }
        Client *client = (Client *)dequeue(&task_queue);
        pthread_mutex_unlock(&queue_mutex);

        // Stopping, and everyone who was waiting has been answered
        if (client == NULL) return NULL;

        if (handle_client(client) >= 400) finish_reading(client->socket);
        close(client->socket);
        free(client);
    }
}

static void add_client(int client_socket, const struct sockaddr_in *address) {
    Client *client = malloc(sizeof(Client));
    if (client == NULL) {
        close(client_socket);
        return;
    }
    client->socket = client_socket;
    inet_ntop(AF_INET, &address->sin_addr, client->address, sizeof(client->address));

    pthread_mutex_lock(&queue_mutex);
    int is_full = task_queue.size >= MAX_WAITING;
    if (!is_full) {
        enqueue(&task_queue, client);
        pthread_cond_signal(&queue_cond);
    }
    pthread_mutex_unlock(&queue_mutex);

    if (is_full) {
        send_text(client_socket, 503, "Retry-After: 1\r\n", 1);
        close(client_socket);
        free(client);
    }
}

static void print_help(const char *program) {
    printf("Usage: %s [options] [folder]\n\n"
           "Serves the files in a folder. Without a folder, it serves the sample pages.\n\n"
           "  -p PORT     port to use (%d)\n"
           "  -t THREADS  clients answered at the same time (%d)\n"
           "  -a          accept other computers too, not only this one\n"
           "  -q          do not print each request\n"
           "  -h          show this help\n", program, DEFAULT_PORT, DEFAULT_THREADS);
}

static int read_number(const char *text, int min, int max, const char *name) {
    char *end;
    long value = strtol(text, &end, 10);
    if (*text == '\0' || *end != '\0' || value < min || value > max) {
        fprintf(stderr, "%s must be a number from %d to %d\n", name, min, max);
        exit(1);
    }
    return (int)value;
}

static void real_folder(const char *folder, char *result) {
    if (realpath(folder, result) == NULL || access(result, R_OK | X_OK) != 0) {
        fprintf(stderr, "Could not open the folder \"%s\": %s\n", folder, strerror(errno));
        exit(1);
    }
}

int main(int argc, char *argv[]) {
    int port = DEFAULT_PORT, threads = DEFAULT_THREADS, is_public = 0, option;
    while ((option = getopt(argc, argv, "p:t:aqh")) != -1) {
        switch (option) {
            case 'p': port = read_number(optarg, 1, 65535, "The port"); break;
            case 't': threads = read_number(optarg, 1, MAX_THREADS, "Threads"); break;
            case 'a': is_public = 1; break;
            case 'q': is_quiet = 1; break;
            case 'h': print_help(argv[0]); return 0;
            default: print_help(argv[0]); return 1;
        }
    }
    setvbuf(stdout, NULL, _IOLBF, 0);

    if (optind < argc) {
        real_folder(argv[optind], site.pages);
    } else {
        real_folder("templates", site.pages);
        real_folder("static", site.styles);
        // Registering Routes
        site.routes = initRoute("/", "index.html");
        addRoute(site.routes, "/about", "about.html");
    }

    // Workers ignore Ctrl+C, so that main() always gets it
    signal(SIGPIPE, SIG_IGN);
    if (pipe(stop_pipe) != 0) {
        perror("Could not start");
        return 1;
    }
    sigset_t stop_signals, before;
    sigemptyset(&stop_signals);
    sigaddset(&stop_signals, SIGINT);
    sigaddset(&stop_signals, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &stop_signals, &before);

    init_queue(&task_queue);
    HTTP_Server http_server;
    init_server(&http_server, port, is_public);

    pthread_t thread_pool[MAX_THREADS];
    for (int i = 0; i < threads; i++) {
        if (pthread_create(&thread_pool[i], NULL, worker_thread, NULL) != 0) {
            fprintf(stderr, "Could not create the threads\n");
            return 1;
        }
    }

    struct sigaction action = { .sa_handler = ask_to_stop };
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);
    pthread_sigmask(SIG_SETMASK, &before, NULL);

    printf("Serving %s at http://localhost:%d with %d threads\n", site.routes == NULL ? site.pages : "the sample pages", port, threads);
    if (site.routes != NULL) inorder(site.routes);
    printf("Press Ctrl+C to stop\n");

    struct pollfd events[2] = { { .fd = http_server.socket, .events = POLLIN }, { .fd = stop_pipe[0], .events = POLLIN } };
    while (1) {
        if (poll(events, 2, -1) < 0) continue; // woken by a signal
        if (events[1].revents != 0) break;

        // Accept a new client connection
        struct sockaddr_in address = { 0 };
        socklen_t length = sizeof(address);
        int client_socket = accept(http_server.socket, (struct sockaddr *)&address, &length);
        if (client_socket < 0) {
            // Too many open files: give the workers a moment to finish some
            if (errno == EMFILE || errno == ENFILE) usleep(10000);
            continue;
        }
        add_client(client_socket, &address);
    }

    // Stop taking new clients, answer everyone who is waiting, then leave
    printf("\nStopping...\n");
    close(http_server.socket);
    pthread_mutex_lock(&queue_mutex);
    is_stopping = 1;
    pthread_cond_broadcast(&queue_cond);
    pthread_mutex_unlock(&queue_mutex);
    for (int i = 0; i < threads; i++) pthread_join(thread_pool[i], NULL);
    freeRoutes(site.routes);
    printf("Stopped\n");
    return 0;
}
