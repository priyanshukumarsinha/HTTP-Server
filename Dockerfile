FROM gcc:14 AS build
WORKDIR /src
COPY Makefile ./
COPY include include
COPY src src
RUN make LDFLAGS=-static

# Only the program and the files to serve go into the final image
FROM scratch
COPY --from=build /src/server /server
COPY templates /app/templates
COPY static /app/static
WORKDIR /app
USER 65534:65534
EXPOSE 6969
ENTRYPOINT ["/server", "-a"]
