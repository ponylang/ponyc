// Net runtime backends require the matching backend auth, and the `_derive`
// auth constructors are private. Each case is in its own method so one type
// error cannot mask another.
use "net"

actor Main
  new create(env: Env) => None

  fun _asio_backend_auth_derive_is_private(env: Env) =>
    let auth = TCPConnectAuth(env.root)
    AsioBackendAuth._derive(auth)

  fun _asio_backend_auth_not_from_connect_auth(env: Env) =>
    AsioBackendAuth(TCPConnectAuth(env.root))

  fun _connected_udp_runtime_backend_needs_auth() =>
    ConnectedUDPRuntimeBackend.close(1)

  fun _runtime_asio_needs_auth() =>
    RuntimeAsio.create_event(1)

  fun _runtime_backend_needs_auth() =>
    RuntimeBackend.close(1)

  fun _runtime_backend_not_from_connect_auth(env: Env) =>
    let auth = TCPConnectAuth(env.root)
    RuntimeBackend(auth).close(1)

  fun _tcp_backend_auth_derive_is_private(env: Env) =>
    let auth = TCPConnectAuth(env.root)
    RuntimeBackend(TCPBackendAuth._derive(auth)).close(1)

  fun _tcp_backend_auth_not_from_connect_auth(env: Env) =>
    let auth = TCPConnectAuth(env.root)
    RuntimeBackend(TCPBackendAuth(auth)).close(1)

  fun _tcp_backend_auth_not_from_listen_auth(env: Env) =>
    TCPBackendAuth(TCPListenAuth(env.root))

  fun _tcp_backend_auth_not_from_server_auth(env: Env) =>
    TCPBackendAuth(TCPServerAuth(env.root))

  fun _tcp_backend_auth_not_from_udp_auth(env: Env) =>
    TCPBackendAuth(UDPAuth(env.root))

  fun _udp_backend_auth_not_from_tcp_auth(env: Env) =>
    UDPBackendAuth(TCPAuth(env.root))

  fun _udp_runtime_backend_needs_auth() =>
    UDPRuntimeBackend.close(1)
