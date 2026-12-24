#include "Response.h"
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

// macOS does not have MSG_NOSIGNAL. main() ignores the signal there
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

const char *status_text(int status) {
    switch (status) {
        case 200: return "OK";
        case 301: return "Moved Permanently";
        case 400: return "Bad Request";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 408: return "Request Timeout";
        case 414: return "URI Too Long";
        case 431: return "Request Header Fields Too Large";
        case 503: return "Service Unavailable";
        default: return "Internal Server Error";
    }
}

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

static int send_header(int client_socket, int status, const char *type, long long length, const char *extra_header) {
    char header[2048];
    int header_length = snprintf(header, sizeof(header),
        "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %lld\r\n"
        "X-Content-Type-Options: nosniff\r\n%sConnection: close\r\n\r\n",
        status, status_text(status), type, length, extra_header == NULL ? "" : extra_header);
    if (header_length < 0 || (size_t)header_length >= sizeof(header)) return -1;
    return send_all(client_socket, header, (size_t)header_length);
}

void send_text(int client_socket, int status, const char *extra_header, int with_body) {
    char body[64];
    int length = snprintf(body, sizeof(body), "%d %s\n", status, status_text(status));
    if (send_header(client_socket, status, "text/plain; charset=utf-8", length, extra_header) == 0 && with_body) {
        send_all(client_socket, body, (size_t)length);
    }
}

void send_file(int client_socket, int status, const char *type, int file, off_t size, int with_body) {
    if (send_header(client_socket, status, type, (long long)size, NULL) != 0 || !with_body) return;

    char part[65536];
    while (size > 0) {
        ssize_t n = read(file, part, size < (off_t)sizeof(part) ? (size_t)size : sizeof(part));
        if (n <= 0 || send_all(client_socket, part, (size_t)n) != 0) return;
        size -= n;
    }
}
