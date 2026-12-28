## Fix `TCPConnection` aborting the program or connecting twice before it has started

A new `TCPConnection` starts when a message that it sends to its actor arrives. Until then, calling `close()`, `send()` or `start_tls()` on it aborted the program:

```pony
new create(auth: TCPConnectAuth) =>
  _tcp_connection =
    TCPConnection.client(auth, "example.com", "80", "", this, this)
  _tcp_connection.close()
```

Now `close()` cancels the connection. It never starts, and your actor gets no callback for it. `send()` returns `SendErrorNotConnected`, and `start_tls()` returns `StartTLSNotConnected`.

In the `notifier` package, a `write()` right after the constructor of `ClientTCPConnection` could abort the program in the same way. Now that data is dropped, as it is for any `write()` before `on_connected`.

If an actor replaced its `TCPConnection` before it had started, the new one started twice. A client connected twice, and a server got `_on_started` twice. If the replacement was a `TCPConnection.none()` placeholder, the program aborted. Now the new one connects once, and a placeholder doesn't start.

Calling `close()`, `send()`, `start_tls()`, `buffer_until()` or `unmute()` on a `none()` placeholder also aborted the program. That doesn't happen anymore.
