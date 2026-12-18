use "net"

actor Main
  new create(env: Env) =>
    TCPBackendAuth(UDPAuth(env.root))
