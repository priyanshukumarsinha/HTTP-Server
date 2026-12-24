CC ?= gcc
CFLAGS ?= -O2 -g -Wall -Wextra
flags = -std=gnu11 $(CFLAGS) -Iinclude -pthread
exec = server
sources = $(wildcard src/*.c)
objects = $(sources:.c=.o)

# Build the executable
$(exec): $(objects)
	$(CC) $(flags) $(objects) $(LDFLAGS) -o $(exec)

# Rule to compile .c files into .o files. -MMD also writes down which headers
# each file uses, so changing a header rebuilds the right files
%.o: %.c
	$(CC) $(flags) -MMD -c $< -o $@

-include $(objects:.o=.d)

# Clean up generated files
clean:
	-rm -f src/*.o src/*.d $(exec)

# Build, then check the running server
test: $(exec)
	python3 tests/run.py

.PHONY: clean test
