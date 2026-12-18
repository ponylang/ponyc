use "net"

actor Main
  new create(env: Env) =>
    let auth = TCPConnectAuth(env.root)
    RuntimeBackend(auth).close(1)
