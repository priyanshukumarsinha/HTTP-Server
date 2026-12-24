#ifndef RESPONSE_H
#define RESPONSE_H

#include <sys/types.h>

// The words for a status, such as "Not Found" for 404
const char *status_text(int status);

// Answers with one line of text. extra_header is NULL, or a full line ending in \r\n
void send_text(int client_socket, int status, const char *extra_header, int with_body);

// Answers with an open file, a part at a time, so a large file needs little memory
void send_file(int client_socket, int status, const char *type, int file, off_t size, int with_body);

#endif
