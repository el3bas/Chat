#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iostream>
#include <string>
#include <thread>
#include <vector>
#include <cstring>

#pragma comment(lib, "Ws2_32.lib")

namespace {

    void recv_worker(SOCKET s) {
        std::vector<char> rx;
        char tmp[1024];

        for (;;) {
            int n = recv(s, tmp, sizeof(tmp), 0);
            if (n <= 0) break;

            rx.insert(rx.end(), tmp, tmp + n);

            while (rx.size() >= sizeof(uint32_t)) {
                uint32_t net_len = 0;
                std::memcpy(&net_len, rx.data(), sizeof(uint32_t));
                uint32_t len = ntohl(net_len);

                size_t frame_sz = sizeof(uint32_t) + len;
                if (rx.size() < frame_sz) break;

                std::string msg(rx.data() + sizeof(uint32_t), len);
                rx.erase(rx.begin(), rx.begin() + frame_sz);

                std::cout << "\n[RECEIVED] " << msg << "\n> " << std::flush;
            }
        }

        std::cout << "\n[Receiver] connection closed.\n";
    }

    bool send_all(SOCKET s, const char* data, size_t len) {
        size_t sent = 0;
        while (sent < len) {
            int chunk = send(s, data + sent, static_cast<int>(len - sent), 0);
            if (chunk <= 0) return false;
            sent += static_cast<size_t>(chunk);
        }
        return true;
    }

} // namespace

int main() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        std::cout << "WSAStartup failed\n";
        return 1;
    }

    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    addrinfo* addr = nullptr;
    if (getaddrinfo("localhost", "8080", &hints, &addr) != 0) {
        std::cout << "getaddrinfo failed\n";
        WSACleanup();
        return 1;
    }

    SOCKET sock = socket(addr->ai_family, addr->ai_socktype, addr->ai_protocol);
    if (sock == INVALID_SOCKET) {
        std::cout << "socket failed\n";
        freeaddrinfo(addr);
        WSACleanup();
        return 1;
    }

    if (connect(sock, addr->ai_addr, static_cast<int>(addr->ai_addrlen)) == SOCKET_ERROR) {
        std::cout << "connect failed\n";
        closesocket(sock);
        freeaddrinfo(addr);
        WSACleanup();
        return 1;
    }
    freeaddrinfo(addr);

    std::cout << "Connected. Type messages (or 'exit' to quit).\n";

    std::thread rx_thread(recv_worker, sock);

    std::string line;
    for (;;) {
        std::cout << "> " << std::flush;
        if (!std::getline(std::cin, line)) break;
        if (line == "exit") break;

        uint32_t net_len = htonl(static_cast<uint32_t>(line.size()));
        if (!send_all(sock, reinterpret_cast<const char*>(&net_len), sizeof(net_len))) break;
        if (!line.empty() && !send_all(sock, line.data(), line.size())) break;
    }

    shutdown(sock, SD_BOTH);
    closesocket(sock);
    rx_thread.join();
    WSACleanup();
    return 0;
}