## Require an auth to make a `net` backend

The `net` package let any code work on a file descriptor that it named by number, with no authority and no FFI. `RuntimeBackend.close(1)` closed the program's standard output, and `PonyAsio.create_event` followed by `PonyAsio.unsubscribe` stopped another actor's socket from getting its events. A package that `--safe` denies FFI could do both.

The types that work on a raw descriptor now need an authority:

- `RuntimeBackend` and any other `TCPBackend` take a `TCPBackendAuth` in their constructor. A `TCPBackendAuth` is made from `AmbientAuth`, `NetAuth` or `TCPAuth`.
- `UDPRuntimeBackend`, `ConnectedUDPRuntimeBackend` and any other `UDPBackend` or `ConnectedUDPBackend` take a `UDPBackendAuth`. It is made from `AmbientAuth`, `NetAuth` or `UDPAuth`.
- `RuntimeAsio` and any other `AsioBackend` take an `AsioBackendAuth`. It is made from `AmbientAuth`, `NetAuth`, `TCPAuth` or `UDPAuth`.
- `PonyAsio` is no longer public. Use a `RuntimeAsio`. It has the same functions, but `create_event` and `create_timer_event` no longer take the actor.

A program that uses `TCPListener`, `TCPConnection`, `UDPSocket` and `ConnectedUDPSocket` with their default backends doesn't change. Each of them makes its backend from the authority it already takes.

A program that implements a backend must add the auth parameter to its constructor. A class passed as a backend type argument gets the authority from the listener, connection or socket that makes it, so it can make the real backend it wraps.

Before:

```pony
class CountingBackend is TCPBackend
  let _real: RuntimeBackend = RuntimeBackend

  new create() => None
```

After:

```pony
class CountingBackend is TCPBackend
  let _real: RuntimeBackend

  new create(auth: TCPBackendAuth) =>
    _real = RuntimeBackend(auth)
```

A program that calls `PonyAsio` must make a `RuntimeAsio`.

Before:

```pony
let event = PonyAsio.create_timer_event(this, nsec)
```

After:

```pony
let asio = RuntimeAsio(AsioBackendAuth(NetAuth(env.root)))
let event = asio.create_timer_event(nsec)
```

A program that only needs a timer can use `Timers` in the `time` package, which needs no authority.
