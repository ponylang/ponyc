use "net"

actor Main
  new create(env: Env) =>
    let auth = TCPConnectAuth(env.root)
    RuntimeBackend(TCPBackendAuth._derive(auth)).close(1)
