use "net"

actor Main
  new create(env: Env) =>
    let auth = TCPConnectAuth(env.root)
    RuntimeBackend(TCPBackendAuth(auth)).close(1)
