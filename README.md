# IOCP TCP Server

A multi-client asynchronous TCP server written in **C++** using the Windows Sockets API (Winsock) and **I/O Completion Ports (IOCP)**.

This project was built to explore Windows asynchronous networking, overlapped I/O, concurrency, and TCP message framing.

## Features

- **Asynchronous connection handling** using `AcceptEx`.
- **Asynchronous data reception** using `WSARecv`.
- **IOCP worker threads** for processing completed I/O operations.
- **Custom operation structures** built around `OVERLAPPED`.
- **Reusable operation pools** to reduce repeated allocations.
- **Length-prefixed message protocol** using a 4-byte network-order message length.
- **TCP stream reconstruction**, handling messages that arrive across multiple receive completions.
- **Basic client lifecycle management**, including connection and disconnection handling.
- **Multiple simultaneous clients**.

## Architecture

The server uses an I/O Completion Port to centralize the handling of asynchronous operations.

### Connection lifecycle

1. The server initializes Winsock and creates a listening socket.
2. The listening socket is associated with an IOCP.
3. `AcceptEx` submits asynchronous connection requests.
4. When a connection completes, the server registers the accepted socket with the IOCP.
5. The server posts an asynchronous receive using `WSARecv`.
6. Worker threads retrieve completed operations through `GetQueuedCompletionStatus`.
7. Completed receive operations are processed and their data is passed to the message parser.
8. The server posts another receive while the client remains connected.

### Simplified flow

```text
                 Listening Socket
                        |
                     AcceptEx
                        |
                  IOCP Completion
                        |
                     OnAccept
                        |
                  Register Client
                        |
                     PostRecv
                        |
                      WSARecv
                        |
                  IOCP Completion
                        |
                 GetQueuedCompletionStatus
                        |
                    OnReceive
                        |
                  Message Parser
                        |
                  Post Next Receive
```

## Message Protocol

The server uses a simple length-prefixed TCP protocol.

Each message consists of:

| Field | Size | Description |
|---|---:|---|
| Message Length | 4 bytes | Unsigned 32-bit integer in network byte order |
| Payload | Variable | Message contents |

For example, a message containing `Hello from client!` is represented as:

```text
[ 00 00 00 13 ][ Hello from client! ]
    4 bytes          19 bytes
```

The server buffers incoming data because TCP is a byte stream. A single receive operation is not guaranteed to contain exactly one complete message.

The parser therefore:
- Waits until the complete length header is available.
- Decodes the expected payload length.
- Waits until the complete payload is available.
- Processes the message.
- Preserves any remaining bytes for subsequent parsing.

The maximum accepted message size is currently **1024 bytes**.

## Memory Management

The project uses reusable operation pools for:

- Accept operations.
- Receive operations.
- Send operations (pool structure prepared for future use).

Operations are acquired from their respective pools and returned after completion or immediate submission failure.

This avoids repeatedly allocating operation structures for every asynchronous request.

## Requirements

- Windows
- Visual Studio 2022 or compatible MSVC toolchain
- Windows SDK
- C++17 or later

Required Windows libraries:

- `Ws2_32.lib`
- `Mswsock.lib`

## Building

1. Clone the repository.
2. Open the solution in Visual Studio.
3. Select the desired build configuration.
4. Build the project.
5. Run the server executable.

The server listens on TCP port `8080`.

A compatible client must send messages using the length-prefixed protocol described above.

## Current Limitations

This is an educational networking project, not a production-ready chat server.

Currently implemented:
- Multiple client connections.
- Asynchronous receiving.
- Message framing and reconstruction.
- Basic disconnection handling.

Not implemented:
- Sending messages from the server to clients.
- Private messaging.
- Chat rooms and message routing.
- User authentication.
- Persistent storage.
- Encryption.
- Graceful server shutdown.

The send operation structure and pool are present as groundwork, but the send pipeline is not implemented.

## Purpose

The main goal of this project was to gain practical experience with:

- Windows IOCP.
- Winsock overlapped I/O.
- Asynchronous socket operations.
- Multithreaded completion processing.
- TCP stream behavior.
- Memory management for asynchronous operations.

It represents my first practical implementation of an IOCP-based multi-client TCP server in C++.

---

**Status:** First project milestone completed.
