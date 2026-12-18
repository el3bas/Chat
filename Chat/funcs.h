#pragma once

#include "struct.h"

void PostAccept(AcceptSlotPool& pool);
void OnAccept(OVERLAPPED* ov, AcceptSlotPool& accept_pool, ReceiveSlotPool& recv_pool, bool ok);

void PostRecv(ReceiveSlotPool& pool, size_t cid);
void OnReceive(OVERLAPPED* ov, DWORD bytes, ReceiveSlotPool& recv_pool, SendSlotPool& send_pool, bool ok);

void OnSend(OVERLAPPED* ov, DWORD bytes, SendSlotPool& send_pool, bool ok);
void QueueOutgoing(SendSlotPool& send_pool, size_t cid, std::vector<char>&& frame);

void DisconnectClient(size_t cid);