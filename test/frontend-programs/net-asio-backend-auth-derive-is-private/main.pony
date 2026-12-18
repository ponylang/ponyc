use "net"

actor Main
  new create(env: Env) =>
    let auth = TCPConnectAuth(env.root)
    AsioBackendAuth._derive(auth)
