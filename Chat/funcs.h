#pragma once

#include "struct.h"

void PostAccept(AcceptSlotPool& pool);
void OnAccept(
    OVERLAPPED* overlapped,
    AcceptSlotPool& acceptPool,
    ReceiveSlotPool& receivePool,
    bool ok);
void OnReceive(
    OVERLAPPED* overlapped,
    DWORD bytesTransferred,
    ReceiveSlotPool& pool,
    bool ok
);
void DisconnectClient(size_t clientID);
void PostRecv(ReceiveSlotPool& pool, size_t clientID);