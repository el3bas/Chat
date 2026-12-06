#include "struct.cpp"

void RecvThread(SOCKET ConnectSocket) {
	char buffer[1024];
	while (true) {
		int received = Recv(ConnectSocket, buffer, sizeof(buffer));
		if (received <= 0) {
			break;
		}
		std::cout << "Received message from server: " << std::string(buffer, received) << std::endl;
	}
}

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
	hints.ai_family = AF_UNSPEC;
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

	std::thread(RecvThread, ConnectSocket).detach();

	while (true) {
		std::string buffer;
		std::getline(std::cin, buffer);
		send(ConnectSocket, buffer.c_str(), buffer.size(), 0);
	}

	closesocket(ConnectSocket);
	WSACleanup();
	return 0;
}