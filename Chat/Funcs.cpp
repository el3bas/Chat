#include "funcs.h"
#include <algorithm>
#include <cstring>

constexpr size_t MAX_MESSAGE_SIZE = 1024;
ServerContext Server{};
std::vector<Client> clients;
std::mutex clientsMutex;
Room MainRoom{};

namespace {

    void dec_ops(size_t cid) {
        if (cid < clients.size() && clients[cid].outstandingOperations > 0) {
            --clients[cid].outstandingOperations;
        }
    }

    void start_send(SendSlotPool& pool, size_t cid) {
        SendSlot* slot = pool.Acquire();
        if (!slot) return;

        bool drop = false;

        {
            std::lock_guard<std::mutex> lock(clientsMutex);

            if (cid >= clients.size() || !clients[cid].connected) {
                pool.Release(slot);
                return;
            }

            Client& c = clients[cid];
            if (c.sendInFlight || c.outgoing.empty() || c.socket == INVALID_SOCKET) {
                pool.Release(slot);
                return;
            }

            SendOperation& op = slot->operation;
            op = SendOperation{};
            op.base.type = OperationType::Send;
            op.clientID = cid;

            const auto& msg = c.outgoing.front();
            size_t left = msg.size() - c.currentSendOffset;
            size_t chunk = std::min<size_t>(left, sizeof(op.buffer));

            std::memcpy(op.buffer, msg.data() + c.currentSendOffset, chunk);
            op.bufferDescriptor.buf = op.buffer;
            op.bufferDescriptor.len = static_cast<ULONG>(chunk);

            c.sendInFlight = true;
            ++c.outstandingOperations;

            DWORD sent = 0;
            int rc = WSASend(
                c.socket,
                &op.bufferDescriptor,
                1,
                &sent,
                0,
                &op.base.overlapped,
                nullptr
            );

            if (rc == SOCKET_ERROR) {
                int err = WSAGetLastError();
                if (err != WSA_IO_PENDING) {
                    c.sendInFlight = false;
                    dec_ops(cid);
                    pool.Release(slot);
                    drop = true;
                }
            }
        }

        if (drop) {
            DisconnectClient(cid);
        }
    }

} // namespace

void PostAccept(AcceptSlotPool& pool) {
    AcceptSlot* slot = pool.Acquire();
    if (!slot) return;

    AcceptOperation& op = slot->operation;
    op = AcceptOperation{};
    op.base.type = OperationType::Accept;

    op.acceptSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (op.acceptSocket == INVALID_SOCKET) {
        pool.Release(slot);
        return;
    }

    DWORD bytes_in = 0;
    BOOL ok = Server.lpfnAcceptEx(
        Server.serverSocket,
        op.acceptSocket,
        op.buffer,
        0,
        sizeof(sockaddr_in) + 16,
        sizeof(sockaddr_in) + 16,
        &bytes_in,
        &op.base.overlapped
    );

    if (!ok && WSAGetLastError() != ERROR_IO_PENDING) {
        closesocket(op.acceptSocket);
        op.acceptSocket = INVALID_SOCKET;
        pool.Release(slot);
    }
}

void OnAccept(OVERLAPPED* ov, AcceptSlotPool& accept_pool, ReceiveSlotPool& recv_pool, bool ok) {
    auto* op = CONTAINING_RECORD(ov, AcceptOperation, base.overlapped);
    auto* slot = CONTAINING_RECORD(op, AcceptSlot, operation);

    if (ok && op->acceptSocket != INVALID_SOCKET) {
        int rc = setsockopt(
            op->acceptSocket,
            SOL_SOCKET,
            SO_UPDATE_ACCEPT_CONTEXT,
            reinterpret_cast<const char*>(&Server.serverSocket),
            sizeof(Server.serverSocket)
        );

        if (rc == 0) {
            HANDLE iocp = CreateIoCompletionPort(
                reinterpret_cast<HANDLE>(op->acceptSocket),
                Server.iocpHandle,
                0,
                0
            );

            if (iocp != nullptr) {
                size_t cid = 0;
                {
                    std::lock_guard<std::mutex> lock(clientsMutex);
                    Client c;
                    c.socket = op->acceptSocket;
                    c.SendingTo = SIZE_MAX;
                    c.room = &MainRoom;
                    c.connected = true;

                    cid = clients.size();
                    clients.push_back(std::move(c));
                    MainRoom.Clients.push_back(cid);
                }

                op->acceptSocket = INVALID_SOCKET;
                PostRecv(recv_pool, cid);
            }
        }
    }

    if (op->acceptSocket != INVALID_SOCKET) {
        closesocket(op->acceptSocket);
        op->acceptSocket = INVALID_SOCKET;
    }

    accept_pool.Release(slot);
    PostAccept(accept_pool);
}

void PostRecv(ReceiveSlotPool& pool, size_t cid) {
    RecvSlot* slot = pool.Acquire();
    if (!slot) return;

    ReceiveOperation& op = slot->operation;
    op = ReceiveOperation{};
    op.base.type = OperationType::Receive;
    op.clientID = cid;
    op.bufferDescriptor.buf = op.buffer;
    op.bufferDescriptor.len = sizeof(op.buffer);

    SOCKET sock = INVALID_SOCKET;
    {
        std::lock_guard<std::mutex> lock(clientsMutex);
        if (cid >= clients.size() || !clients[cid].connected) {
            pool.Release(slot);
            return;
        }
        sock = clients[cid].socket;
        ++clients[cid].outstandingOperations;
    }

    DWORD bytes = 0;
    DWORD flags = 0;
    int rc = WSARecv(sock, &op.bufferDescriptor, 1, &bytes, &flags, &op.base.overlapped, nullptr);

    if (rc == SOCKET_ERROR) {
        int err = WSAGetLastError();
        if (err != WSA_IO_PENDING) {
            {
                std::lock_guard<std::mutex> lock(clientsMutex);
                dec_ops(cid);
            }
            pool.Release(slot);
            DisconnectClient(cid);
            std::cout << "recv err (" << cid << "): " << err << '\n';
        }
    }
}

void OnReceive(OVERLAPPED* ov, DWORD bytes, ReceiveSlotPool& recv_pool, SendSlotPool& send_pool, bool ok) {
    auto* op = CONTAINING_RECORD(ov, ReceiveOperation, base.overlapped);
    auto* slot = CONTAINING_RECORD(op, RecvSlot, operation);
    size_t cid = op->clientID;

    bool drop = !ok || bytes == 0;
    bool bad_frame = false;

    std::vector<std::vector<char>> frames;
    std::vector<size_t> targets;

    if (!drop) {
        std::lock_guard<std::mutex> lock(clientsMutex);
        if (cid >= clients.size() || !clients[cid].connected) {
            drop = true;
        }
        else {
            Client& c = clients[cid];
            c.incoming.insert(c.incoming.end(), op->buffer, op->buffer + bytes);

            while (c.incoming.size() >= sizeof(uint32_t)) {
                uint32_t net_len = 0;
                std::memcpy(&net_len, c.incoming.data(), sizeof(uint32_t));
                uint32_t len = ntohl(net_len);

                if (len > MAX_MESSAGE_SIZE) {
                    bad_frame = true;
                    break;
                }

                size_t total = sizeof(uint32_t) + len;
                if (c.incoming.size() < total) break;

                frames.emplace_back(c.incoming.begin(), c.incoming.begin() + total);
                c.incoming.erase(c.incoming.begin(), c.incoming.begin() + total);
            }

            if (!frames.empty() && !bad_frame) {
                for (size_t i = 0; i < clients.size(); ++i) {
                    if (i != cid && clients[i].connected) {
                        targets.push_back(i);
                    }
                }
            }
        }
    }

    {
        std::lock_guard<std::mutex> lock(clientsMutex);
        dec_ops(cid);
    }

    recv_pool.Release(slot);

    if (drop || bad_frame) {
        DisconnectClient(cid);
        return;
    }

    for (const auto& f : frames) {
        for (size_t dst : targets) {
            std::vector<char> copy = f;
            QueueOutgoing(send_pool, dst, std::move(copy));
        }
    }

    PostRecv(recv_pool, cid);
}

void QueueOutgoing(SendSlotPool& send_pool, size_t cid, std::vector<char>&& frame) {
    bool kick = false;

    {
        std::lock_guard<std::mutex> lock(clientsMutex);
        if (cid >= clients.size() || !clients[cid].connected) return;

        Client& c = clients[cid];
        c.outgoing.push_back(std::move(frame));
        kick = !c.sendInFlight;
    }

    if (kick) {
        start_send(send_pool, cid);
    }
}

void OnSend(OVERLAPPED* ov, DWORD bytes, SendSlotPool& send_pool, bool ok) {
    auto* op = CONTAINING_RECORD(ov, SendOperation, base.overlapped);
    size_t cid = op->clientID;
    auto* slot = CONTAINING_RECORD(op, SendSlot, operation);
    send_pool.Release(slot);

    bool drop = false;

    {
        std::lock_guard<std::mutex> lock(clientsMutex);
        if (cid >= clients.size()) return;

        Client& c = clients[cid];
        dec_ops(cid);

        if (!c.connected) return;

        if (!ok) {
            drop = true;
        }
        else {
            c.currentSendOffset += bytes;
            c.sendInFlight = false;

            if (!c.outgoing.empty() && c.currentSendOffset >= c.outgoing.front().size()) {
                c.outgoing.pop_front();
                c.currentSendOffset = 0;
            }

            if (c.outgoing.empty()) return;
        }
    }

    if (drop) {
        DisconnectClient(cid);
        return;
    }

    start_send(send_pool, cid);
}

void DisconnectClient(size_t cid) {
    std::lock_guard<std::mutex> lock(clientsMutex);

    if (cid >= clients.size()) return;

    Client& c = clients[cid];
    if (!c.connected) return;

    c.connected = false;

    if (c.socket != INVALID_SOCKET) {
        shutdown(c.socket, SD_BOTH);
        closesocket(c.socket);
        c.socket = INVALID_SOCKET;
    }

    if (c.room != nullptr) {
        auto& members = c.room->Clients;
        members.erase(std::remove(members.begin(), members.end(), cid), members.end());
        c.room = nullptr;
    }

    c.incoming.clear();
    c.outgoing.clear();
    c.currentSendOffset = 0;
    c.sendInFlight = false;
}