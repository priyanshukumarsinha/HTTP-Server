#ifndef REQUEST_H
#define REQUEST_H

#define MAX_REQUEST 8192
#define MAX_PATH 1024

typedef struct Request {
    char method[16];
    char path[MAX_PATH]; // decoded, without the part after '?'. Always starts with '/'
} Request;

// Reads one request. Returns 0 when it is fine, -1 when the client went away,
// or the HTTP status to answer with, such as 400
int read_request(int client_socket, Request *request);

#endif
