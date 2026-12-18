use "net"

actor Main
  new create(env: Env) =>
    TCPBackendAuth(TCPServerAuth(env.root))
