#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <netinet/in.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>
#include <sys/time.h>

#include "queue.h"

#include "HTTP_Server.h"
#include "Response.h"
#include "Routes.h"

// Thread pool size
#define THREAD_POOL_SIZE 4

// Struct to pass data to threads
typedef struct {
    int client_socket;
    struct Route *route;
} ThreadArgs;

// Task queue and synchronization
Queue task_queue;
pthread_mutex_t queue_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t queue_cond = PTHREAD_COND_INITIALIZER;

// Sends every byte, even if the system takes them in parts
static int send_all(int client_socket, const char *data, size_t length) {
    size_t sent = 0;
    while (sent < length) {
        // MSG_NOSIGNAL: a client that hangs up must not stop the server
        ssize_t n = send(client_socket, data + sent, length - sent, MSG_NOSIGNAL);
        if (n <= 0) {
            return -1;
        }
        sent += (size_t)n;
    }
    return 0;
}

static void send_response(int client_socket, const char *status, const char *type, const char *body, size_t length) {
    char header[256];
    int header_length = snprintf(header, sizeof(header),
        "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
        status, type, length);

    if (send_all(client_socket, header, (size_t)header_length) == 0) {
        send_all(client_socket, body, length);
    }
}

static void handle_client(int client_socket, struct Route *route) {
    // A silent client may hold a worker for five seconds at most
    struct timeval timeout = { .tv_sec = 5, .tv_usec = 0 };
    setsockopt(client_socket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

    char request[8192];
    ssize_t received = read(client_socket, request, sizeof(request) - 1);
    if (received <= 0) {
        close(client_socket);
        return;
    }
    request[received] = '\0';

    // The first line looks like: GET /about HTTP/1.1
    char method[16], path[1024];
    if (sscanf(request, "%15s %1023s", method, path) != 2) {
        const char *message = "Bad request";
        send_response(client_socket, "400 Bad Request", "text/plain", message, strlen(message));
        printf("400 unreadable request\n");
        close(client_socket);
        return;
    }

    char file[256];
    const char *status = "200 OK";
    const char *type = "text/html";

    if (strncmp(path, "/static/", 8) == 0) {
        snprintf(file, sizeof(file), "static/index.css");
        type = "text/css";
    } else {
        struct Route *destination = search(route, path);
        if (destination == NULL) {
            status = "404 Not Found";
        }
        snprintf(file, sizeof(file), "templates/%s", destination == NULL ? "404.html" : destination->value);
    }

    size_t length = 0;
    char *body = render_static_file(file, &length);
    if (body == NULL) {
        const char *message = "Page file is missing";
        status = "500 Internal Server Error";
        send_response(client_socket, status, "text/plain", message, strlen(message));
    } else {
        send_response(client_socket, status, type, body, length);
        free(body);
    }

    printf("%.3s %s %s\n", status, method, path);
    close(client_socket);
}

// Worker thread function
void *worker_thread(void *arg) {
    while (1) {
        pthread_mutex_lock(&queue_mutex);

        // Wait for tasks in the queue
        while (is_queue_empty(&task_queue)) {
            pthread_cond_wait(&queue_cond, &queue_mutex);
        }

        // Get a task from the queue
        ThreadArgs *task = (ThreadArgs *)dequeue(&task_queue);

        pthread_mutex_unlock(&queue_mutex);

        // Handle the client
        int client_socket = task->client_socket;
        struct Route *route = task->route;

        handle_client(client_socket, route);
        free(task);
    }
    return NULL;
}


int main() {

    // Create a thread pool
    pthread_t thread_pool[THREAD_POOL_SIZE];
    for (int i = 0; i < THREAD_POOL_SIZE; i++) {
        if (pthread_create(&thread_pool[i], NULL, worker_thread, NULL) != 0) {
            perror("Error creating thread");
            return 1;
        }
    }

    // initialize the task queue
    init_queue(&task_queue);


    // Initiate HTTP_Server
    HTTP_Server http_server;
    init_server(&http_server, 6969);

    // Registering Routes
    struct Route *route = initRoute("/", "index.html");
    addRoute(route, "/about", "about.html");

    printf("\n====================================\n");
    printf("=========ALL AVAILABLE ROUTES========\n");
    inorder(route);

    while (1) {
        // Accept a new client connection
        int client_socket = accept(http_server.socket, NULL, NULL);
        if (client_socket < 0) {
            perror("Error accepting client");
            continue;
        }

        // Allocate memory for thread arguments
        ThreadArgs *args = malloc(sizeof(ThreadArgs));
        args->client_socket = client_socket;
        args->route = route;

        // Add the client socket to the task queue
        pthread_mutex_lock(&queue_mutex);
        // task_queue.push(args);
        enqueue(&task_queue, args);
        pthread_cond_signal(&queue_cond);
        pthread_mutex_unlock(&queue_mutex);
    }

    return 0;
}
