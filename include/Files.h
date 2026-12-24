#ifndef FILES_H
#define FILES_H

#include <sys/types.h>

// Opens the file for a path inside the folder root, which must come from realpath().
// Returns an open file and fills in its size and type, or one of the values below.
#define FILE_NOT_FOUND -1
#define FILE_IS_FOLDER -2 // the path needs a '/' at the end
int open_file(const char *root, const char *path, off_t *size, const char **type);

#endif
