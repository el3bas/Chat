# IOCP Chat Server

This is my first C++ networking project.

I made a simple chat server using Winsock and IOCP. The idea was to learn how networking works at a lower level instead of relying on libraries that handle everything for me.

The server can accept multiple clients, receive messages and forward them to other clients. It uses asynchronous I/O with IOCP and multiple worker threads.

While working on it, I learned a lot about sockets, TCP, asynchronous operations, threads, mutexes and handling memory for pending operations. I also had to deal with things like incomplete messages and partial sends, which were more complicated than I expected.

I built it using C++, Winsock2, Windows API, AcceptEx, WSARecv and WSASend.

It's still a pretty basic project. There are no user accounts, database, message history or graphical interface. I mainly wanted to get the networking part working and understand what was happening behind the scenes.

There is definitely room for improvement, but this is where I'm leaving the first version.
