#include "Request.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>

// A slow or silent client may hold a worker for this many seconds at most
#define MAX_SECONDS 5

static double now_seconds(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = (char)tolower((unsigned char)c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

// Turns %20 into a space and so on, and "//" into "/". Returns -1 if the path cannot be trusted
static int decode_path(const char *raw, char *path) {
    size_t length = 0;
    for (; *raw != '\0' && *raw != '?' && *raw != '#'; raw++) {
        int c = (unsigned char)*raw;
        if (c == '%') {
            int high = hex_value(raw[1]);
            int low = high < 0 ? -1 : hex_value(raw[2]);
            if (low < 0) return -1;
            c = high * 16 + low;
            raw += 2;
        }
        // Control characters have no place in a path, and a zero would end the text early
        if (c < 32 || c == 127) return -1;
        if (c == '/' && length > 0 && path[length - 1] == '/') continue;
        if (length + 1 >= MAX_PATH) return -1;
        path[length++] = (char)c;
    }
    path[length] = '\0';
    return path[0] == '/' ? 0 : -1;
}

int read_request(int client_socket, Request *request) {
    char text[MAX_REQUEST + 1];
    size_t length = 0;
    double stop_at = now_seconds() + MAX_SECONDS;

    // A request can arrive in several pieces. It ends with an empty line
    while (1) {
        double left = stop_at - now_seconds();
        if (left <= 0) return 408;
        struct timeval timeout = { .tv_sec = (time_t)left, .tv_usec = (suseconds_t)((left - (time_t)left) * 1e6) + 1 };
        if (timeout.tv_usec > 999999) timeout.tv_usec = 999999;
        setsockopt(client_socket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

        ssize_t received = recv(client_socket, text + length, MAX_REQUEST - length, 0);
        if (received == 0) return -1;
        if (received < 0) return now_seconds() >= stop_at ? 408 : -1;

        // The empty line can start in the piece before this one
        size_t search_from = length > 3 ? length - 3 : 0;
        length += (size_t)received;
        text[length] = '\0';
        if (strlen(text) != length) return 400; // a zero byte in the request
        if (strstr(text + search_from, "\r\n\r\n") || strstr(text + search_from, "\n\n")) break;
        if (length == MAX_REQUEST) return 431;
    }

    // The first line looks like: GET /about HTTP/1.1
    char raw_path[MAX_PATH], version[16];
    char *line_end = strpbrk(text, "\r\n");
    if (line_end != NULL) *line_end = '\0';
    if (strlen(text) >= MAX_PATH) return 414;
    if (sscanf(text, "%15s %1023s %15s", request->method, raw_path, version) != 3) return 400;
    if (strncmp(version, "HTTP/1.", 7) != 0) return 400;
    return decode_path(raw_path, request->path) == 0 ? 0 : 400;
}
