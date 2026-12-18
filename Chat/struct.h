#pragma once

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <mswsock.h>
#include <iostream>
#include <thread>
#include <vector>
#include <deque>
#include <string>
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

    std::deque<std::vector<char>> outgoing;
    size_t currentSendOffset = 0;
    bool sendInFlight = false;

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
    size_t clientID = 0;
};

struct SendOperation {
    OperationHeader base{};
    WSABUF bufferDescriptor{};
    char buffer[1024]{};
    size_t clientID = 0;
};

struct ServerContext {
    SOCKET serverSocket = INVALID_SOCKET;
    HANDLE iocpHandle = nullptr;
    LPFN_ACCEPTEX lpfnAcceptEx = nullptr;
};

extern ServerContext Server;

template <typename OpT>
class FixedSlotPool {
public:
    struct Node {
        OpT operation{};
        Node* next = nullptr;
    };

private:
    std::vector<Node*> blocks_;
    Node* free_head_ = nullptr;
    static constexpr size_t kChunkSize = 10;
    std::mutex mtx_;

    void grow() {
        auto* chunk = new Node[kChunkSize];
        blocks_.push_back(chunk);
        for (size_t i = 0; i < kChunkSize; ++i) {
            chunk[i].next = free_head_;
            free_head_ = &chunk[i];
        }
    }

public:
    FixedSlotPool() {
        grow();
    }

    ~FixedSlotPool() {
        for (Node* block : blocks_) {
            delete[] block;
        }
    }

    FixedSlotPool(const FixedSlotPool&) = delete;
    FixedSlotPool& operator=(const FixedSlotPool&) = delete;

    Node* Acquire() {
        std::lock_guard<std::mutex> lock(mtx_);
        if (!free_head_) {
            grow();
        }
        Node* node = free_head_;
        free_head_ = free_head_->next;
        node->next = nullptr;
        return node;
    }

    void Release(Node* node) {
        if (!node) return;
        std::lock_guard<std::mutex> lock(mtx_);
        node->next = free_head_;
        free_head_ = node;
    }
};

using AcceptSlot = FixedSlotPool<AcceptOperation>::Node;
using RecvSlot = FixedSlotPool<ReceiveOperation>::Node;
using SendSlot = FixedSlotPool<SendOperation>::Node;

using AcceptSlotPool = FixedSlotPool<AcceptOperation>;
using ReceiveSlotPool = FixedSlotPool<ReceiveOperation>;
using SendSlotPool = FixedSlotPool<SendOperation>;