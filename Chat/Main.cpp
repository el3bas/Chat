
#pragma once

#include "funcs.h"

#pragma comment(lib, "Ws2_32.lib")
#pragma comment(lib, "Mswsock.lib")

void Worker(
    AcceptSlotPool& acceptPool,
    ReceiveSlotPool& receivePool,
    SendSlotPool& sendPool
) {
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
            
        }

        OperationHeader* operationHeader =
            reinterpret_cast<OperationHeader*>(completedOverlapped);

        switch (operationHeader->type) {
        case OperationType::Accept:
            OnAccept(&operationHeader->overlapped, acceptPool, receivePool, result);
			std::cout << "Accept operation completed.\n";
            break;

        case OperationType::Receive:
            OnReceive(&operationHeader->overlapped, bytesTransferred, receivePool, result);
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

    return 0;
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

    if (bind(
        Server.serverSocket,
        result->ai_addr,
        static_cast<int>(result->ai_addrlen)
    ) == SOCKET_ERROR) {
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
        0
    )) {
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

    int iResult = WSAIoctl(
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

int start() {
    int Result = SetWSA();
    if (Result == 1) return 1;

    Result = LisSock();
    if (Result == 1) return 1;

    Result = IOCP();
    if (Result == 1) return 1;

    Result = RetAcceptEx();
    if (Result == 1) return 1;

    return 0;
}

int main() {
    if (start()) return 1;

    AcceptSlotPool acceptpool;
    ReceiveSlotPool receivepool;
    SendSlotPool sendpool;

    PostAccept(acceptpool);

    std::vector<std::thread> workers;

    for (int i = 0; i < 8; ++i) {
        workers.emplace_back(
            Worker,
            std::ref(acceptpool),
            std::ref(receivepool),
            std::ref(sendpool)
        );
    }

    for (auto& worker : workers) {
        worker.join();
    }


    return 0;
}
