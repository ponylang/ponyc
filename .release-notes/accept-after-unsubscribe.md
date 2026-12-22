## Fix a listener accepting after it closes itself in `_on_accept`

If you closed a `TCPListener` in its `_on_accept`, the listener still tried to accept another connection. On Windows, it could get a connection that was already waiting. On other platforms, its socket was closed by then, and the operating system could have given the socket's descriptor to another socket. If that was a listening socket that blocks, the program could hang. If a connection was waiting on that socket, your listener could get it. If you use your own backend and its `accept` still returned connections, the listener kept accepting them until it reached its limit.

The listener now stops accepting when you close it.

`pony_os_accept`, the runtime function behind this, now returns -1 for an event that the actor has unsubscribed. If you call it directly, you could get a connection for such an event before, as long as its socket was open. Accept the last connections before you unsubscribe the event.
