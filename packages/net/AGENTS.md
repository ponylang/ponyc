# Net package

## Architecture

A client connect subscribes one socket per resolved address at once (Happy Eyeballs). Whichever connects first becomes the connection's own event; the rest are stragglers, and each has to be unsubscribed and its fd closed when its event arrives. That is why every state handles `own_event` and `foreign_event` separately, and what `_UnconnectedClosing` drains.

### Connection lifecycle

`TCPConnection` uses separate states for connecting, TLS negotiation, ordinary I/O, and shutdown. See the [connection state implementations](_connection_state.pony) for the transitions.

`_Open.close()` starts graceful shutdown. Queued writes must drain before the connection can send FIN. `_ClientConnecting.close()` enters `_UnconnectedClosing` to clean up outstanding attempts before reporting connection failure.

## Traps

- If the actor that owns a `UDPSocket` or `ConnectedUDPSocket` handles `dispose()` before `_finish_initialization()`, the socket must stay closed and skip the bind.

- **One read loop; keep `_on_received` out of `_ssl_poll()`.** An earlier design had `_ssl_poll()` deliver application data from a second loop of its own, so mute and the liveness check had to be written twice. Both shipped as bugs before the second copy existed.

- **`_ssl` is a `_TLSState`, not `(SSL | None)`.** `(SSL | None)` was the earlier design. It records whether a session exists but not whether one may be used, and that ambiguity was a segfault.

- **Mint the send token before the flush.** The flush can close the connection, so a token minted after it loses the terminal callback for a send whose bytes already went out. It is also why `send()` returns `SendAccepted` rather than the token: `_on_sent` is a direct call, so the application has to be holding the token before the flush runs. Keep every error return upstream of the mint, so an errored send burns no token id.

- **`_on_send_failed` is deferred; `_on_sent` is not.** `_on_sent` was deferred too, for the same-looking reason, and it was wrong: a send reaching the OS is its own event, and queueing it let callbacks for later events overtake it.

- **The hard-close reason is the `_HardCloseCause` argument, not a field.** An earlier design set one of three fields (`_connect_timed_out` and the like) right before an argumentless `hard_close()` and dug it back out after. Do not put it back in a field.

- **`close_notify` is deferred to `_Closing.drained()`, not sent in `_Open.close()`.** `ssl.close()` calls `SSL_shutdown`, which makes `SSL_read` return `SSL_ERROR_ZERO_RETURN` — buffered TLS records the read loop has not yet delivered are lost.

- **`_set_unwriteable()` before `_asio.resubscribe_write()`.** The ponyc epoll backend's `pony_asio_event_resubscribe()` only includes `EPOLLOUT` when `!ev->writeable`. After `_dispatch_io_event()` sets writeable, the flag stays true, so a later resubscribe is a no-op for the write side. Clear the flag first.

- **Drop stale foreign readiness messages in `_event_notify` before dispatching to a connection state.** kqueue can deliver separate read and write notifications for one socket. By the time the second message arrives, the connection may already have unsubscribed the event and closed its socket. Repeating cleanup can close a file descriptor the OS has reassigned. See the [`net/StaleForeignEventDropped` regression test](_test_stale_foreign_event.pony).

## Conventions

- `_Unreachable()` in a branch the compiler cannot prove impossible, rather than an empty `else`.
- The runtime will not exit while an actor holds a live I/O resource, so a test has to dispose any actor that might still hold one when it ends, or CI hangs. That is the client a listener creates in `_on_listening` and every server actor returned from `_on_accept`. Happy Eyeballs can deliver more than one connection per client connect (one per resolved address), so store accepted servers in `let _servers: Array[Type]`, push in `_on_accept`, and iterate in `dispose`/`_on_closed`.
- Tests bind listeners and sockets to port `"0"` (OS-assigned ephemeral port) and retrieve the actual port from `local_address()` in the ready callback (`_on_listening` for TCP, `_on_bound` for UDP, `_on_connected` for connected UDP). This avoids conflicts when multiple test runs execute concurrently on the same machine.
- `\nodoc\` on test classes.
- A new test goes in the `_test_*.pony` file for its functional area, registered in `Main.tests()` in `_test.pony`, which holds only the test runner.
- Each example has a file-level docstring saying what it demonstrates, uses the Listener/Server/Client actor structure, and uses a unique port. Adding one means placing it under the appropriate `examples/networking/` subdirectory and adding it to `examples/README.md` under the Networking section.
