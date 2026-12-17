#include "funcs.h"
#include <algorithm>

constexpr size_t MAX_MESSAGE_SIZE = 1024;
ServerContext Server{};
std::vector<Client> clients;
std::mutex clientsMutex;
Room MainRoom{};

void PostAccept(AcceptSlotPool& pool) {
    AcceptSlot* slot = pool.Acquire();

    if (!slot)
        return;

    AcceptOperation& op = slot->operation;

    op = AcceptOperation{};
    op.base.type = OperationType::Accept;

    op.acceptSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    if (op.acceptSocket == INVALID_SOCKET) {
        pool.Release(slot);
        return;
    }

    DWORD bytesReceived = 0;

    BOOL result = Server.lpfnAcceptEx(
        Server.serverSocket,
        op.acceptSocket,
        op.buffer,
        0,
        sizeof(sockaddr_in) + 16,
        sizeof(sockaddr_in) + 16,
        &bytesReceived,
        &op.base.overlapped
    );

    if (!result && WSAGetLastError() != ERROR_IO_PENDING) {
        closesocket(op.acceptSocket);
        op.acceptSocket = INVALID_SOCKET;
        pool.Release(slot);
    }
}

void OnAccept(
    OVERLAPPED* overlapped,
    AcceptSlotPool& acceptPool,
    ReceiveSlotPool& receivePool,
    bool ok
) {
    AcceptOperation* op = CONTAINING_RECORD(
        overlapped,
        AcceptOperation,
        base.overlapped
    );

    AcceptSlot* slot = CONTAINING_RECORD(
        op,
        AcceptSlot,
        operation
    );

    if (ok && op->acceptSocket != INVALID_SOCKET) {

        int result = setsockopt(
            op->acceptSocket,
            SOL_SOCKET,
            SO_UPDATE_ACCEPT_CONTEXT,
            reinterpret_cast<const char*>(&Server.serverSocket),
            sizeof(Server.serverSocket)
        );

        if (result == 0) {

            HANDLE associated = CreateIoCompletionPort(
                reinterpret_cast<HANDLE>(op->acceptSocket),
                Server.iocpHandle,
                0,
                0
            );

            if (associated != nullptr) {

                size_t clientID;

                {
                    std::lock_guard<std::mutex> lock(clientsMutex);

                    Client newClient;
                    newClient.socket = op->acceptSocket;
                    newClient.SendingTo = SIZE_MAX;
                    newClient.room = &MainRoom;
                    newClient.connected = true;

                    clientID = clients.size();

                    clients.push_back(std::move(newClient));
                    MainRoom.Clients.push_back(clientID);
                }

                op->acceptSocket = INVALID_SOCKET;

                PostRecv(receivePool, clientID);
            }
        }
    }

    if (op->acceptSocket != INVALID_SOCKET) {
        closesocket(op->acceptSocket);
        op->acceptSocket = INVALID_SOCKET;
    }

    acceptPool.Release(slot);
    PostAccept(acceptPool);
}


void PostRecv(ReceiveSlotPool& pool, size_t clientID) {

    RecvSlot* slot = pool.Acquire();

    if (!slot)
        return;

    ReceiveOperation& op = slot->operation;

    op = ReceiveOperation{};
    op.base.type = OperationType::Receive;
    op.clientID = clientID;

    op.bufferDescriptor.buf = op.buffer;
    op.bufferDescriptor.len = sizeof(op.buffer);

    SOCKET clientSocket;

    {
        std::lock_guard<std::mutex> lock(clientsMutex);

        if (clientID >= clients.size() || !clients[clientID].connected) {
            pool.Release(slot);
            return;
        }

        clientSocket = clients[clientID].socket;
        ++clients[clientID].outstandingOperations;
    }

    DWORD bytesReceived = 0;
    DWORD flags = 0;

    int result = WSARecv(
        clientSocket,
        &op.bufferDescriptor,
        1,
        &bytesReceived,
        &flags,
        &op.base.overlapped,
        nullptr
    );

    if (result == SOCKET_ERROR) {

        int error = WSAGetLastError();

        if (error != WSA_IO_PENDING) {

            {
                std::lock_guard<std::mutex> lock(clientsMutex);

                if (clientID < clients.size()) {
                    --clients[clientID].outstandingOperations;
                }
            }

            pool.Release(slot);

            DisconnectClient(clientID);

            std::cout << "WSARecv failed for client "
                << clientID << ": " << error << '\n';
        }
    }
}

void OnReceive(
    OVERLAPPED* overlapped,
    DWORD bytesTransferred,
    ReceiveSlotPool& pool,
    bool ok
) {
    std::cout << "OnReceive called\n";
    ReceiveOperation* op = CONTAINING_RECORD(
        overlapped,
        ReceiveOperation,
        base.overlapped
    );

    RecvSlot* slot = CONTAINING_RECORD(
        op,
        RecvSlot,
        operation
    );

    size_t clientID = op->clientID;

    bool disconnect = !ok || bytesTransferred == 0;
    bool invalidPacket = false;

    if (!disconnect) {

        std::lock_guard<std::mutex> lock(clientsMutex);

        if (clientID >= clients.size() || !clients[clientID].connected) {
            disconnect = true;
        }
        else {

            Client& client = clients[clientID];

            client.incoming.insert(
                client.incoming.end(),
                op->buffer,
                op->buffer + bytesTransferred
            );

            while (true) {

                if (client.incoming.size() < sizeof(uint32_t))
                    break;

                uint32_t networkLength;

                memcpy(
                    &networkLength,
                    client.incoming.data(),
                    sizeof(uint32_t)
                );

                uint32_t messageLength = ntohl(networkLength);

                if (messageLength > MAX_MESSAGE_SIZE) {
                    invalidPacket = true;
                    break;
                }

                size_t totalSize = sizeof(uint32_t) + messageLength;

                if (client.incoming.size() < totalSize)
                    break;

                std::string message(
                    client.incoming.data() + sizeof(uint32_t),
                    messageLength
                );

                // TODO: Route the complete message.
                std::cout << "Received message from client " << clientID
					<< ": " << message << '\n';
                client.incoming.erase(
                    client.incoming.begin(),
                    client.incoming.begin() + totalSize
                );
            }
        }
    }

    {
        std::lock_guard<std::mutex> lock(clientsMutex);

        if (clientID < clients.size() &&
            clients[clientID].outstandingOperations > 0) {

            --clients[clientID].outstandingOperations;
        }
    }

    pool.Release(slot);

    if (disconnect || invalidPacket) {
        DisconnectClient(clientID);
        return;
    }

    PostRecv(pool, clientID);
}

void DisconnectClient(size_t clientID) {

    std::lock_guard<std::mutex> lock(clientsMutex);

    if (clientID >= clients.size())
        return;

    Client& client = clients[clientID];

    if (!client.connected)
        return;

    client.connected = false;

    if (client.socket != INVALID_SOCKET) {

        shutdown(client.socket, SD_BOTH);
        closesocket(client.socket);

        client.socket = INVALID_SOCKET;
    }

    // Remove from its room.
    if (client.room != nullptr) {

        auto& members = client.room->Clients;

        members.erase(
            std::remove(members.begin(), members.end(), clientID),
            members.end()
        );

        client.room = nullptr;
    }

    client.incoming.clear();
}