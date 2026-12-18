use "net"

actor Main
  new create(env: Env) =>
    RuntimeBackend.close(1)
