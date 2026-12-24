#ifndef RESPONSE_H
#define RESPONSE_H

#include <stddef.h>

// Reads a whole file. Returns NULL if it cannot be read.
// The caller frees the result. The length is written to size.
char *render_static_file(const char *fileName, size_t *size);

#endif
