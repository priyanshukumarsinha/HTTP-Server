#include "Response.h"
#include <stdio.h>
#include <stdlib.h>

char *render_static_file(const char *filename, size_t *size) {
    FILE *file = fopen(filename, "rb");
    if (file == NULL) {
        return NULL;
    }

    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (file_size < 0) {
        fclose(file);
        return NULL;
    }

    char *data = malloc((size_t)file_size + 1);
    if (data == NULL) {
        fclose(file);
        return NULL;
    }

    *size = fread(data, 1, (size_t)file_size, file);
    data[*size] = '\0';
    fclose(file);
    return data;
}
