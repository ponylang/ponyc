# Net package

## Architecture

A client connect subscribes one socket per resolved address at once (Happy Eyeballs). Whichever connects first becomes the connection's own event, and `_establish_connection` cancels the rest: it unsubscribes each one and closes its fd. A message for a cancelled attempt can still arrive, and has no effect. Until one connects, every attempt's event is a `foreign_event`. After a `close()` in that phase, `_UnconnectedClosing` drains the attempts.

### Connection lifecycle

`TCPConnection` uses separate states for connecting, TLS negotiation, ordinary I/O, and shutdown. See the [connection state implementations](_connection_state.pony) for the transitions.

`_Open.close()` starts graceful shutdown. Queued writes must drain before the connection can send FIN. `_ClientConnecting.close()` enters `_UnconnectedClosing` to clean up outstanding attempts before reporting connection failure.

## Traps

- **In `_finish_initialization()`, start a socket only if it hasn't started, hasn't been closed, and isn't a `none()` placeholder.** Each new socket sends this message to its actor, and the actor applies it to the socket it has when the message arrives. That can be a different socket from the one that sent it. Without the check for a closed socket, a `TCPListener` listened after `dispose()` and the program never ended. Without the check for a started one, a replacement socket opened twice and leaked the first descriptor. See [#9083](https://github.com/ponylang/ponyc/issues/9083).

- **One read loop; keep `_on_received` out of `_ssl_poll()`.** An earlier design had `_ssl_poll()` deliver application data from a second loop of its own, so mute and the liveness check had to be written twice. Both shipped as bugs before the second copy existed.

- **Re-arm write interest when you need a fresh write notification.** If the event is still marked writeable, call `_set_unwriteable()` before `_asio_ops().resubscribe_write(_event)`. While the flag is set, the epoll backend omits `EPOLLOUT` and leaves write interest disabled. See [the TLS shutdown change that needed this re-arm](https://github.com/ponylang/lori/pull/358).

- **Drop stale foreign readiness messages in `_event_notify` before dispatching to a connection state.** kqueue can deliver separate read and write notifications for one socket. By the time the second message arrives, the connection may already have unsubscribed the event and closed its socket. Repeating cleanup can close a file descriptor the OS has reassigned. See the [`net/StaleForeignEventDropped` regression test](_test_stale_foreign_event.pony).

## Conventions

- Code that can run on a `none()` placeholder matches on the backend field, not through `_tcp_ops()`, `_asio_ops()` or `_udp_ops()`, which end the program on a placeholder. An application can call a public method on a placeholder, so a public method must not need a backend.
- `_InvariantViolation()` in a branch that runs only if this package's own offset or size bookkeeping is wrong, and `_Unreachable()` in any other branch the compiler cannot prove impossible. Never an empty `else`.
- The runtime will not exit while an actor holds a live I/O resource, so a test has to dispose any actor that might still hold one when it ends, or CI hangs. That is the client a listener creates in `_on_listening` and every server actor returned from `_on_accept`. Happy Eyeballs can deliver more than one connection per client connect (one per resolved address), so store accepted servers in `let _servers: Array[Type]`, push in `_on_accept`, and iterate in `dispose`/`_on_closed`.
- Tests bind listeners and sockets to port `"0"` (OS-assigned ephemeral port) and retrieve the actual port from `local_address()` in the ready callback (`_on_listening` for TCP, `_on_bound` for UDP, `_on_connected` for connected UDP). This avoids conflicts when multiple test runs execute concurrently on the same machine.
- `\nodoc\` on test classes.
- Register new tests in the package's `Main.tests()`.
