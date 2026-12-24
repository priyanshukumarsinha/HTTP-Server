#include "HTTP_Server.h"
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>

void init_server(HTTP_Server * http_server, int port, int is_public) {
	http_server->port = port;

	int server_socket = socket(AF_INET, SOCK_STREAM, 0);
	if (server_socket < 0) {
		perror("Could not create the socket");
		exit(1);
	}

	// Lets the server restart straight away on the same port
	int reuse = 1;
	setsockopt(server_socket, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

	struct sockaddr_in server_address = { 0 };
	server_address.sin_family = AF_INET;
	server_address.sin_port = htons((uint16_t)port);
	server_address.sin_addr.s_addr = htonl(is_public ? INADDR_ANY : INADDR_LOOPBACK);

	if (bind(server_socket, (struct sockaddr *) &server_address, sizeof(server_address)) < 0) {
		perror("Could not use the port");
		exit(1);
	}

	if (listen(server_socket, 1024) < 0) {
		perror("Could not listen on the port");
		exit(1);
	}

	http_server->socket = server_socket;
}
