use "net"

actor Main
  new create(env: Env) =>
    UDPRuntimeBackend.close(1)
