#pragma once


#pragma once

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <mswsock.h>
#include <iostream>
#include <thread>
#include <vector>
#include <mutex>

struct Room {
    std::vector<size_t> Clients;
    size_t RoomId = 0;
};

struct Client {
    SOCKET socket = INVALID_SOCKET;
    size_t SendingTo = SIZE_MAX;
    Room* room = nullptr;

    std::vector<char> incoming;

    bool connected = false;
    size_t outstandingOperations = 0;
};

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
    size_t clientID;
};

struct SendOperation {
    OperationHeader base{};
    WSABUF bufferDescriptor{};
    char buffer[1024]{};
};

struct ServerContext {
    SOCKET serverSocket = INVALID_SOCKET;
    HANDLE iocpHandle = nullptr;
    LPFN_ACCEPTEX lpfnAcceptEx = nullptr;
};

extern ServerContext Server;

struct AcceptSlot {
    AcceptOperation operation{};
    AcceptSlot* next = nullptr;
};

class AcceptSlotPool {
private:
    std::vector<AcceptSlot*> blocks;
    AcceptSlot* freeHead = nullptr;
    static constexpr int CHUNK_SIZE = 10;
    std::mutex PoolKey;

    void AddChunk() {
        AcceptSlot* newChunk = new AcceptSlot[CHUNK_SIZE];
        blocks.push_back(newChunk);

        for (int i = 0; i < CHUNK_SIZE; ++i) {
            newChunk[i].next = freeHead;
            freeHead = &newChunk[i];
        }
    }

public:
    AcceptSlotPool() { AddChunk(); }

    AcceptSlot* Acquire() {
        std::lock_guard<std::mutex> lock(PoolKey);

        if (!freeHead) AddChunk();

        AcceptSlot* slot = freeHead;
        freeHead = freeHead->next;
        slot->next = nullptr;

        return slot;
    }

    void Release(AcceptSlot* slot) {
        std::lock_guard<std::mutex> lock(PoolKey);
        slot->next = freeHead;
        freeHead = slot;
    }

    ~AcceptSlotPool() {
        for (AcceptSlot* block : blocks)
            delete[] block;
    }

    AcceptSlotPool(const AcceptSlotPool&) = delete;
    AcceptSlotPool& operator=(const AcceptSlotPool&) = delete;
};

struct RecvSlot {
    ReceiveOperation operation{};
    RecvSlot* next = nullptr;
};

class ReceiveSlotPool {
private:
    std::vector<RecvSlot*> blocks;
    RecvSlot* freeHead = nullptr;
    static constexpr int CHUNK_SIZE = 10;
    std::mutex PoolKey;

    void AddChunk() {
        RecvSlot* newChunk = new RecvSlot[CHUNK_SIZE];
        blocks.push_back(newChunk);

        for (int i = 0; i < CHUNK_SIZE; ++i) {
            newChunk[i].next = freeHead;
            freeHead = &newChunk[i];
        }
    }

public:
    ReceiveSlotPool() { AddChunk(); }

    RecvSlot* Acquire() {
        std::lock_guard<std::mutex> lock(PoolKey);

        if (!freeHead) AddChunk();

        RecvSlot* slot = freeHead;
        freeHead = freeHead->next;
        slot->next = nullptr;

        return slot;
    }

    void Release(RecvSlot* slot) {
        std::lock_guard<std::mutex> lock(PoolKey);
        slot->next = freeHead;
        freeHead = slot;
    }

    ~ReceiveSlotPool() {
        for (RecvSlot* block : blocks)
            delete[] block;
    }

    ReceiveSlotPool(const ReceiveSlotPool&) = delete;
    ReceiveSlotPool& operator=(const ReceiveSlotPool&) = delete;
};

struct SendSlot {
    SendOperation operation{};
    SendSlot* next = nullptr;
};

class SendSlotPool {
private:
    std::vector<SendSlot*> blocks;
    SendSlot* freeHead = nullptr;
    static constexpr int CHUNK_SIZE = 10;
    std::mutex PoolKey;

    void AddChunk() {
        SendSlot* newChunk = new SendSlot[CHUNK_SIZE];
        blocks.push_back(newChunk);

        for (int i = 0; i < CHUNK_SIZE; ++i) {
            newChunk[i].next = freeHead;
            freeHead = &newChunk[i];
        }
    }

public:
    SendSlotPool() { AddChunk(); }

    SendSlot* Acquire() {
        std::lock_guard<std::mutex> lock(PoolKey);

        if (!freeHead) AddChunk();

        SendSlot* slot = freeHead;
        freeHead = freeHead->next;
        slot->next = nullptr;

        return slot;
    }

    void Release(SendSlot* slot) {
        std::lock_guard<std::mutex> lock(PoolKey);
        slot->next = freeHead;
        freeHead = slot;
    }

    ~SendSlotPool() {
        for (SendSlot* block : blocks)
            delete[] block;
    }

    SendSlotPool(const SendSlotPool&) = delete;
    SendSlotPool& operator=(const SendSlotPool&) = delete;
};
