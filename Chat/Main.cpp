
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <mswsock.h>
#include <iostream>

#pragma comment(lib, "Ws2_32.lib")
#pragma comment(lib, "Mswsock.lib")

struct AcceptOperation {
    OVERLAPPED overlapped{};
    SOCKET acceptSocket = INVALID_SOCKET;
    char buffer[(sizeof(sockaddr_in) + 16) * 2]{};
};
struct ReceiveOperation {
    OVERLAPPED overlapped{};
    WSABUF bufferDescriptor{};
    char buffer[1024]{};
};

int main() {

    // 1. Initialize Winsock
    WSADATA wsaData;

    int iResult = WSAStartup(MAKEWORD(2, 2), &wsaData);

    if (iResult != 0) {
        std::cout << "WSAStartup failed: " << iResult << '\n';
        return 1;
    }

    // 2. Resolve server address
    addrinfo hints{};
    addrinfo* result = nullptr;

    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    hints.ai_flags = AI_PASSIVE;

    iResult = getaddrinfo(nullptr, "8080", &hints, &result);

    if (iResult != 0) {
        std::cout << "getaddrinfo failed: " << iResult << '\n';
        WSACleanup();
        return 1;
    }

    // 3. Create listening socket
    SOCKET serverSocket = socket(
        result->ai_family,
        result->ai_socktype,
        result->ai_protocol
    );

    if (serverSocket == INVALID_SOCKET) {
        std::cout << "socket failed: " << WSAGetLastError() << '\n';
        freeaddrinfo(result);
        WSACleanup();
        return 1;
    }

    // 4. Bind
    if (bind(serverSocket, result->ai_addr,
        static_cast<int>(result->ai_addrlen)) == SOCKET_ERROR) {
        std::cout << "bind failed: " << WSAGetLastError() << '\n';
        closesocket(serverSocket);
        freeaddrinfo(result);
        WSACleanup();
        return 1;
    }

    freeaddrinfo(result);

    // 5. Listen
    if (listen(serverSocket, SOMAXCONN) == SOCKET_ERROR) {
        std::cout << "listen failed: " << WSAGetLastError() << '\n';
        closesocket(serverSocket);
        WSACleanup();
        return 1;
    }

    // 6. Create IOCP
    HANDLE hIOCP = CreateIoCompletionPort(
        INVALID_HANDLE_VALUE,
        nullptr,
        0,
        0
    );

    if (hIOCP == nullptr) {
        std::cout << "IOCP creation failed: " << GetLastError() << '\n';
        closesocket(serverSocket);
        WSACleanup();
        return 1;
    }

    // 7. Associate listening socket with IOCP
    HANDLE hResult = CreateIoCompletionPort(
        (HANDLE)serverSocket,
        hIOCP,
        (ULONG_PTR)serverSocket,
        0
    );

    if (hResult == nullptr) {
        std::cout << "Failed to associate server socket: "
            << GetLastError() << '\n';
        CloseHandle(hIOCP);
        closesocket(serverSocket);
        WSACleanup();
        return 1;
    }

    std::cout << "Server listening. IOCP created successfully.\n";

    // 8. Retrieve AcceptEx function pointer
    LPFN_ACCEPTEX lpfnAcceptEx = nullptr;
    GUID guidAcceptEx = WSAID_ACCEPTEX;
    DWORD bytesReturned = 0;

    iResult = WSAIoctl(
        serverSocket,
        SIO_GET_EXTENSION_FUNCTION_POINTER,
        &guidAcceptEx,
        sizeof(guidAcceptEx),
        &lpfnAcceptEx,
        sizeof(lpfnAcceptEx),
        &bytesReturned,
        nullptr,
        nullptr
    );

    if (iResult == SOCKET_ERROR) {
        std::cout << "WSAIoctl failed: "
            << WSAGetLastError() << '\n';
        CloseHandle(hIOCP);
        closesocket(serverSocket);
        WSACleanup();
        return 1;
    }

    // 9. Create an accept operation
    AcceptOperation operation{};

    operation.acceptSocket = socket(
        AF_INET,
        SOCK_STREAM,
        IPPROTO_TCP
    );

    if (operation.acceptSocket == INVALID_SOCKET) {
        std::cout << "Accept socket creation failed: "
            << WSAGetLastError() << '\n';
        CloseHandle(hIOCP);
        closesocket(serverSocket);
        WSACleanup();
        return 1;
    }

    // 10. Submit asynchronous accept
    DWORD bytesReceived = 0;

    BOOL accepted = lpfnAcceptEx(
        serverSocket,
        operation.acceptSocket,
        operation.buffer,
        0,
        sizeof(sockaddr_in) + 16,
        sizeof(sockaddr_in) + 16,
        &bytesReceived,
        &operation.overlapped
    );

    if (!accepted) {
        int error = WSAGetLastError();

        if (error != ERROR_IO_PENDING) {
            std::cout << "AcceptEx submission failed: "
                << error << '\n';

            closesocket(operation.acceptSocket);
            CloseHandle(hIOCP);
            closesocket(serverSocket);
            WSACleanup();
            return 1;
        }
    }

    std::cout << "AcceptEx submitted successfully.\n";

    DWORD bytesTransferred = 0;
    ULONG_PTR completionKey = 0;
    OVERLAPPED* completedOverlapped = nullptr;

     GetQueuedCompletionStatus(
        hIOCP,
        &bytesTransferred,
        &completionKey,
        &completedOverlapped,
        INFINITE
    );

    AcceptOperation* completedOperation =
        CONTAINING_RECORD(
            completedOverlapped,
            AcceptOperation,
            overlapped
        );
    if (!result) {
        std::cout << "GetQueuedCompletionStatus failed: "
            << GetLastError() << '\n';
        closesocket(completedOperation->acceptSocket);
        CloseHandle(hIOCP);
        closesocket(serverSocket);
        WSACleanup();
        return 1;
    }
    setsockopt(
        completedOperation->acceptSocket,
        SOL_SOCKET,
        SO_UPDATE_ACCEPT_CONTEXT,
        (char*)&serverSocket,
        sizeof(serverSocket)
    );
    hResult = CreateIoCompletionPort(
        (HANDLE)completedOperation->acceptSocket,
        hIOCP,
        (ULONG_PTR)completedOperation->acceptSocket,
        0
    );
    if (hResult == nullptr) {
        std::cout << "Failed to associate accepted socket: "
            << GetLastError() << '\n';
        closesocket(completedOperation->acceptSocket);
        CloseHandle(hIOCP);
        closesocket(serverSocket);
        WSACleanup();
        return 1;
	}
    ReceiveOperation receiveOperation{};
    receiveOperation.bufferDescriptor.len =
        sizeof(receiveOperation.buffer);

    receiveOperation.bufferDescriptor.buf =
        receiveOperation.buffer;

    DWORD flags = 0;
    DWORD receivedBytes = 0;

    int recvResult = WSARecv(
        completedOperation->acceptSocket,
        &receiveOperation.bufferDescriptor,
        1,
        &receivedBytes,
        &flags,
        &receiveOperation.overlapped,
        nullptr
    );

    GetQueuedCompletionStatus(
        hIOCP,
        &bytesTransferred,
        &completionKey,
        &completedOverlapped,
        INFINITE
	);

    ReceiveOperation* completedReceive =
        CONTAINING_RECORD(
            completedOverlapped,
            ReceiveOperation,
            overlapped
        );
    std::cout << "Received data: "
        << std::string(completedReceive->buffer, bytesTransferred)
		<< '\n';
    // IMPORTANT:
    // Do not destroy operation or close its sockets while
    // the asynchronous operation is still pending.
    //
    // Next: retrieve the completion using
    // GetQueuedCompletionStatus.

    // Temporary: no cleanup here because the operation
    // has not yet been collected and handled.
	std::cin.get();

    return 0;
}
