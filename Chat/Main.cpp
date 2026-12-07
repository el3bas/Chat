
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <mswsock.h>
#include <iostream>
#include <thread>

#pragma comment(lib, "Ws2_32.lib")
#pragma comment(lib, "Mswsock.lib")

enum class OperationType {
    Accept,
    Receive,
	Send
};
struct OperationHeader {
    OVERLAPPED overlapped{};
    OperationType type;
};

struct AcceptOperation {
	OperationHeader base{};
    SOCKET acceptSocket = INVALID_SOCKET;
    char buffer[(sizeof(sockaddr_in) + 16) * 2]{};
};
struct ReceiveOperation {
	OperationHeader base{};
    WSABUF bufferDescriptor{};
    char buffer[1024]{};
};
struct SendOperation {
    OperationHeader base{};
    WSABUF bufferDescriptor{};
    char buffer[1024]{};
};

struct ServerContext {
    SOCKET serverSocket = INVALID_SOCKET;
    HANDLE iocpHandle = nullptr;
    LPFN_ACCEPTEX lpfnAcceptEx;
};

ServerContext Server{};

void Worker(){
    DWORD bytesTransferred = 0;
    ULONG_PTR completionKey = 0;
    OVERLAPPED* completedOverlapped = nullptr;

    while (true) {
        BOOL result = GetQueuedCompletionStatus(
            Server.iocpHandle,
            &bytesTransferred,
            &completionKey,
            &completedOverlapped,
            INFINITE
        );
        if (!result) {
            std::cout << "GetQueuedCompletionStatus failed: "
                << GetLastError() << '\n';
            continue;
        }
        OperationHeader* operationHeader =
            reinterpret_cast<OperationHeader*>(completedOverlapped);
        switch (operationHeader->type) {
        case OperationType::Accept:
            std::cout << "Accept operation completed.\n";
            break;
        case OperationType::Receive:
            std::cout << "Receive operation completed.\n";
            break;
        case OperationType::Send:
            std::cout << "Send operation completed.\n";
            break;
        default:
            std::cout << "Unknown operation type.\n";
            break;
        }
	}
}

int SetWSA() {
    WSADATA wsaData{};
    int iResult = WSAStartup(MAKEWORD(2, 2), &wsaData);

    if (iResult != 0) {
        std::cout << "WSAStartup failed: " << iResult << '\n';
        return 1;
    }
    else return 0;
}

int LisSock() {
    addrinfo hints{};
    addrinfo* result = nullptr;

    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    hints.ai_flags = AI_PASSIVE;

    int iResult = getaddrinfo(nullptr, "8080", &hints, &result);

    if (iResult != 0) {
        std::cout << "getaddrinfo failed: " << iResult << '\n';
        WSACleanup();
        return 1;
    }

    Server.serverSocket = socket(
        result->ai_family,
        result->ai_socktype,
        result->ai_protocol
    );

    if (Server.serverSocket == INVALID_SOCKET) {
        std::cout << "socket failed: " << WSAGetLastError() << '\n';
        freeaddrinfo(result);
        WSACleanup();
        return 1;
    }

    if (bind(Server.serverSocket, result->ai_addr,
        static_cast<int>(result->ai_addrlen)) == SOCKET_ERROR) {
        std::cout << "bind failed: " << WSAGetLastError() << '\n';
        freeaddrinfo(result);
        closesocket(Server.serverSocket);
        WSACleanup();
        return 1;
    }

    freeaddrinfo(result);

    if (listen(Server.serverSocket, SOMAXCONN) == SOCKET_ERROR) {
        std::cout << "listen failed: " << WSAGetLastError() << '\n';
        closesocket(Server.serverSocket);
        WSACleanup();
        return 1;
    }
    return 0;
}

int IOCP() {
    Server.iocpHandle = CreateIoCompletionPort(
        INVALID_HANDLE_VALUE, nullptr, 0, 0
    );

    if (!Server.iocpHandle) {
        std::cout << "IOCP creation failed: " << GetLastError() << '\n';
        closesocket(Server.serverSocket);
        WSACleanup();
        return 1;
    }

    if (!CreateIoCompletionPort(
        (HANDLE)Server.serverSocket,
        Server.iocpHandle,
        (ULONG_PTR)Server.serverSocket,
        0)) {
        std::cout << "Socket association failed: " << GetLastError() << '\n';
        CloseHandle(Server.iocpHandle);
        closesocket(Server.serverSocket);
        WSACleanup();
        return 1;
    }
    return 0;
}

int RetAcceptEx() {
    GUID guidAcceptEx = WSAID_ACCEPTEX;
    DWORD bytesReturned = 0;

    SOCKET iResult = WSAIoctl(
        Server.serverSocket,
        SIO_GET_EXTENSION_FUNCTION_POINTER,
        &guidAcceptEx,
        sizeof(guidAcceptEx),
        &Server.lpfnAcceptEx,
        sizeof(Server.lpfnAcceptEx),
        &bytesReturned,
        nullptr,
        nullptr
    );

    if (iResult == SOCKET_ERROR) {
        std::cout << "WSAIoctl failed: " << WSAGetLastError() << '\n';
        CloseHandle(Server.iocpHandle);
        closesocket(Server.serverSocket);
        WSACleanup();
        return 1;
    }
    return 0;
}

int main() {
    int Result = SetWSA();
    if (Result == 1) return 1;

    Result = LisSock();
    if (Result == 1) return 1;

	Result = IOCP();
    if (Result == 1) return 1;

    Result = RetAcceptEx();
    if (Result == 1) return 1;

    // Keep this operation alive while AcceptEx is pending.
    AcceptOperation operation{};
    operation.base.type = OperationType::Accept;

    operation.acceptSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    if (operation.acceptSocket == INVALID_SOCKET) {
        std::cout << "Accept socket creation failed: "
            << WSAGetLastError() << '\n';
        CloseHandle(Server.iocpHandle);
        closesocket(Server.serverSocket);
        WSACleanup();
        return 1;
    }

    DWORD bytesReceived = 0;

    BOOL accepted = Server.lpfnAcceptEx(
        Server.serverSocket,
        operation.acceptSocket,
        operation.buffer,
        0,
        sizeof(sockaddr_in) + 16,
        sizeof(sockaddr_in) + 16,
        &bytesReceived,
        &operation.base.overlapped
    );

    if (!accepted && WSAGetLastError() != ERROR_IO_PENDING) {
        std::cout << "AcceptEx submission failed: "
            << WSAGetLastError() << '\n';
        closesocket(operation.acceptSocket);
        CloseHandle(Server.iocpHandle);
        closesocket(Server.serverSocket);
        WSACleanup();
        return 1;
    }

    std::cout << "AcceptEx submitted. Waiting for client...\n";

    std::thread worker(Worker);
    worker.join();

    std::cin.get();

    return 0;
}
