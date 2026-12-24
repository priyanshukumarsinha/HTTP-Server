#include "Files.h"
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *TYPES[][2] = {
    { "html", "text/html; charset=utf-8" },
    { "css", "text/css; charset=utf-8" },
    { "js", "text/javascript; charset=utf-8" },
    { "mjs", "text/javascript; charset=utf-8" },
    { "json", "application/json" },
    { "txt", "text/plain; charset=utf-8" },
    { "md", "text/plain; charset=utf-8" },
    { "svg", "image/svg+xml" },
    { "png", "image/png" },
    { "jpg", "image/jpeg" },
    { "jpeg", "image/jpeg" },
    { "gif", "image/gif" },
    { "webp", "image/webp" },
    { "ico", "image/x-icon" },
    { "pdf", "application/pdf" },
    { "woff2", "font/woff2" },
    { "wasm", "application/wasm" },
    { "mp4", "video/mp4" },
};

static const char *type_of(const char *file) {
    const char *dot = strrchr(file, '.');
    for (size_t i = 0; dot != NULL && i < sizeof(TYPES) / sizeof(TYPES[0]); i++) {
        if (strcasecmp(dot + 1, TYPES[i][0]) == 0) return TYPES[i][1];
    }
    return "application/octet-stream";
}

int open_file(const char *root, const char *path, off_t *size, const char **type) {
    // Names that start with a dot are private: "..", ".git", ".env"
    if (strstr(path, "/.") != NULL) return FILE_NOT_FOUND;

    char wanted[PATH_MAX], real[PATH_MAX];
    size_t path_length = strlen(path);
    int is_folder = path_length > 0 && path[path_length - 1] == '/';
    int written = snprintf(wanted, sizeof(wanted), "%s%s%s", root, path, is_folder ? "index.html" : "");
    if (written < 0 || (size_t)written >= sizeof(wanted)) return FILE_NOT_FOUND;

    // realpath() follows links, so a link that leads out of the folder is caught here
    if (realpath(wanted, real) == NULL) return FILE_NOT_FOUND;
    size_t root_length = strcmp(root, "/") == 0 ? 0 : strlen(root);
    if (strncmp(real, root, root_length) != 0 || (real[root_length] != '/' && real[root_length] != '\0')) return FILE_NOT_FOUND;

    // O_NONBLOCK: opening a named pipe must not hang a worker
    int file = open(real, O_RDONLY | O_NONBLOCK);
    struct stat info = { 0 };
    if (file < 0) return FILE_NOT_FOUND;
    if (fstat(file, &info) != 0 || !S_ISREG(info.st_mode)) {
        close(file);
        return S_ISDIR(info.st_mode) && !is_folder ? FILE_IS_FOLDER : FILE_NOT_FOUND;
    }
    *size = info.st_size;
    *type = type_of(real);
    return file;
}
