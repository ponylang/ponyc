use "net"

actor Main
  new create(env: Env) =>
    ConnectedUDPRuntimeBackend.close(1)
