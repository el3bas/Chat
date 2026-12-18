#pragma once

#include "funcs.h"

#pragma comment(lib, "Ws2_32.lib")
#pragma comment(lib, "Mswsock.lib")

void worker_loop(AcceptSlotPool& accept_pool, ReceiveSlotPool& recv_pool, SendSlotPool& send_pool) {
    DWORD bytes = 0;
    ULONG_PTR key = 0;
    OVERLAPPED* ov = nullptr;

    for (;;) {
        BOOL ok = GetQueuedCompletionStatus(Server.iocpHandle, &bytes, &key, &ov, INFINITE);

        if (!ok) {
            DWORD err = GetLastError();
            if (err != ERROR_NETNAME_DELETED && err != ERROR_OPERATION_ABORTED) {
                std::cout << "gqcs err: " << err << '\n';
            }
            if (!ov) continue;
        }

        auto* hdr = reinterpret_cast<OperationHeader*>(ov);

        switch (hdr->type) {
        case OperationType::Accept:
            OnAccept(&hdr->overlapped, accept_pool, recv_pool, ok != FALSE);
            break;
        case OperationType::Receive:
            OnReceive(&hdr->overlapped, bytes, recv_pool, send_pool, ok != FALSE);
            break;
        case OperationType::Send:
            OnSend(&hdr->overlapped, bytes, send_pool, ok != FALSE);
            break;
        default:
            std::cout << "bad op type\n";
            break;
        }
    }
}

namespace {

    int init_wsa() {
        WSADATA wsa{};
        int rc = WSAStartup(MAKEWORD(2, 2), &wsa);
        if (rc != 0) {
            std::cout << "WSAStartup: " << rc << '\n';
            return 1;
        }
        return 0;
    }

    int bind_listen() {
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_protocol = IPPROTO_TCP;
        hints.ai_flags = AI_PASSIVE;

        addrinfo* res = nullptr;
        int rc = getaddrinfo(nullptr, "8080", &hints, &res);
        if (rc != 0) {
            std::cout << "getaddrinfo: " << rc << '\n';
            WSACleanup();
            return 1;
        }

        Server.serverSocket = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        if (Server.serverSocket == INVALID_SOCKET) {
            std::cout << "socket: " << WSAGetLastError() << '\n';
            freeaddrinfo(res);
            WSACleanup();
            return 1;
        }

        BOOL reuse = TRUE;
        setsockopt(Server.serverSocket, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

        if (bind(Server.serverSocket, res->ai_addr, static_cast<int>(res->ai_addrlen)) == SOCKET_ERROR) {
            std::cout << "bind: " << WSAGetLastError() << '\n';
            freeaddrinfo(res);
            closesocket(Server.serverSocket);
            WSACleanup();
            return 1;
        }
        freeaddrinfo(res);

        if (listen(Server.serverSocket, SOMAXCONN) == SOCKET_ERROR) {
            std::cout << "listen: " << WSAGetLastError() << '\n';
            closesocket(Server.serverSocket);
            WSACleanup();
            return 1;
        }

        return 0;
    }

    int setup_iocp() {
        Server.iocpHandle = CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 0);
        if (!Server.iocpHandle) {
            std::cout << "CreateIoCompletionPort: " << GetLastError() << '\n';
            closesocket(Server.serverSocket);
            WSACleanup();
            return 1;
        }

        if (!CreateIoCompletionPort(reinterpret_cast<HANDLE>(Server.serverSocket),
            Server.iocpHandle,
            static_cast<ULONG_PTR>(Server.serverSocket), 0)) {
            std::cout << "iocp attach: " << GetLastError() << '\n';
            CloseHandle(Server.iocpHandle);
            closesocket(Server.serverSocket);
            WSACleanup();
            return 1;
        }

        return 0;
    }

    int load_acceptex() {
        GUID guid = WSAID_ACCEPTEX;
        DWORD out_bytes = 0;

        int rc = WSAIoctl(
            Server.serverSocket,
            SIO_GET_EXTENSION_FUNCTION_POINTER,
            &guid, sizeof(guid),
            &Server.lpfnAcceptEx, sizeof(Server.lpfnAcceptEx),
            &out_bytes, nullptr, nullptr
        );

        if (rc == SOCKET_ERROR) {
            std::cout << "WSAIoctl AcceptEx: " << WSAGetLastError() << '\n';
            CloseHandle(Server.iocpHandle);
            closesocket(Server.serverSocket);
            WSACleanup();
            return 1;
        }

        return 0;
    }

    int boot_server() {
        if (init_wsa()) return 1;
        if (bind_listen()) return 1;
        if (setup_iocp()) return 1;
        if (load_acceptex()) return 1;
        return 0;
    }

} // namespace

int main() {
    if (boot_server()) return 1;

    AcceptSlotPool accept_pool;
    ReceiveSlotPool recv_pool;
    SendSlotPool send_pool;

    for (int i = 0; i < 4; ++i) {
        PostAccept(accept_pool);
    }

    std::vector<std::thread> pool;
    pool.reserve(8);
    for (int i = 0; i < 8; ++i) {
        pool.emplace_back(worker_loop, std::ref(accept_pool), std::ref(recv_pool), std::ref(send_pool));
    }

    for (auto& t : pool) {
        t.join();
    }

    return 0;
}