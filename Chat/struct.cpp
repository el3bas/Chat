#pragma once

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iostream>
#include <thread>
#include <string>

#pragma pack(push, 1)
struct message {
	uint32_t length;
	char* load;
};
#pragma pack(pop)

int Recv(SOCKET ConnectSocket, char* buffer, int length) {
	message msg;
	int totalReceived = 0;
	while (totalReceived < 4) {
		int received = recv(ConnectSocket, buffer + totalReceived,
			4 - totalReceived, 0);

		if (received <= 0)
			return -1;

		totalReceived += received;
	}

	memcpy(&msg.length, buffer, sizeof(msg.length));
	msg.length = ntohl(msg.length);

	if (msg.length > length) { return -1; }
	while (totalReceived < msg.length + 4)
	{
		int received = recv(ConnectSocket, buffer + totalReceived,
			msg.length + 4 - totalReceived, 0);

		if (received <= 0)
			return -1;

		totalReceived += received;
	}
	return totalReceived;
}