#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <mswsock.h>
#include <iostream>
#include <string>

int main() {
	// Initialize Winsock
	WSADATA wsaData;
	int iResult = WSAStartup(MAKEWORD(2, 2), &wsaData);
	if (iResult != 0) {
		std::cout << "WSAStartup failed: " << iResult << std::endl;
		return 1;
	}
	else {
		std::cout << "Winsock initialized successfully." << std::endl;
	}

	struct addrinfo* result = NULL, hints;

	ZeroMemory(&hints, sizeof(hints));
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_protocol = IPPROTO_TCP;

	iResult = getaddrinfo("localhost", "8080", &hints, &result);
	if (iResult != 0) {
		std::cout << "getaddrinfo failed: " << iResult << std::endl;
		WSACleanup();
		return 1;
	}
	else {
		std::cout << "Address info retrieved successfully." << std::endl;
	}

	SOCKET ConnectSocket = socket(result->ai_family, result->ai_socktype, result->ai_protocol);
	if (ConnectSocket == INVALID_SOCKET) {
		std::cout << "socket failed: " << WSAGetLastError() << std::endl;
		freeaddrinfo(result);
		WSACleanup();
		return 1;
	}
	else {
		std::cout << "Socket created successfully." << std::endl;
	}
	if (connect(ConnectSocket, result->ai_addr, (int)result->ai_addrlen) == SOCKET_ERROR) {
		std::cout << "connect failed: " << WSAGetLastError() << std::endl;
		closesocket(ConnectSocket);
		WSACleanup();
		return 1;
	}
	else {
		std::cout << "Connected to server successfully." << std::endl;
	}
	std::string message;

	while (true) {
		std::cout << "Enter message to send (or 'exit' to quit): ";
		std::getline(std::cin, message);
		if (message == "exit") {
			break;
		}
		uint32_t messageLength = htonl(
			static_cast<uint32_t>(message.size())
		);

		send(ConnectSocket,
			reinterpret_cast<const char*>(&messageLength),
			sizeof(messageLength), 0);
		send(ConnectSocket, message.data(),
			static_cast<int>(message.size()), 0);
	}
	closesocket(ConnectSocket);
	WSACleanup();
	return 0;
}