use "net"

actor Main
  new create(env: Env) =>
    UDPBackendAuth(TCPAuth(env.root))
