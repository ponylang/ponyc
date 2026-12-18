primitive NetAuth
  """
  Authority to use the network. Made from `AmbientAuth`. The root of
  the network authority hierarchy; the TCP, UDP and DNS authorities below are
  made from it, and so are `TCPBackendAuth`, `UDPBackendAuth` and
  `AsioBackendAuth`.
  """
  new create(from: AmbientAuth) =>
    None

primitive TCPAuth
  """
  Authority to use TCP. Made from `AmbientAuth` or `NetAuth`.

  The holder can make a `TCPBackendAuth` and an `AsioBackendAuth`. See those
  types for what they allow.
  """
  new create(from: (AmbientAuth | NetAuth)) =>
    None

primitive TCPListenAuth
  """
  Authority to open a TCP listener. Made from `AmbientAuth`, `NetAuth`, or
  `TCPAuth`. Passed to `TCPListener`.

  The holder can get a `TCPBackendAuth` and an `AsioBackendAuth`. See those
  types for what they allow.
  """
  new create(from: (AmbientAuth | NetAuth | TCPAuth)) =>
    None

primitive TCPConnectAuth
  """
  Authority to open an outbound TCP connection. Made from `AmbientAuth`,
  `NetAuth`, or `TCPAuth`. Passed to the `TCPConnection` client constructors.

  The holder can get a `TCPBackendAuth` and an `AsioBackendAuth`. See those
  types for what they allow.
  """
  new create(from: (AmbientAuth | NetAuth | TCPAuth)) =>
    None

primitive TCPServerAuth
  """
  Authority to run the server side of an accepted TCP connection. Made from
  `AmbientAuth`, `NetAuth`, `TCPAuth`, or `TCPListenAuth`. Passed to the
  `TCPConnection` server constructors.

  Those constructors take a descriptor number and do not check that a listener
  accepted it. The holder can read from, write to, and close any descriptor
  the program has open.

  The holder can get a `TCPBackendAuth` and an `AsioBackendAuth`. See those
  types for what they allow.
  """
  new create(from: (AmbientAuth | NetAuth | TCPAuth | TCPListenAuth)) =>
    None

primitive DNSAuth
  """
  Authority to perform DNS resolution. Made from `AmbientAuth` or `NetAuth`.
  Passed to `DNS` methods and optionally to `NetAddress.name()` for reverse
  lookup.
  """
  new create(from: (AmbientAuth | NetAuth)) =>
    None

primitive UDPAuth
  """
  Authority to use UDP. Made from `AmbientAuth` or `NetAuth`. Passed to
  `UDPSocket`.

  The holder can make a `UDPBackendAuth` and an `AsioBackendAuth`. See those
  types for what they allow.
  """
  new create(from: (AmbientAuth | NetAuth)) =>
    None

primitive TCPBackendAuth
  """
  Authority to make a `TCPBackend`, such as `RuntimeBackend`. A TCP backend
  works on the descriptor number it is given. The holder can listen and
  connect. It can also close or shut down any descriptor the program has open,
  and read its addresses.

  Made from `AmbientAuth`, `NetAuth`, or `TCPAuth`. Passed to the constructor
  of a `TCPBackend`.

  A program that uses `TCPListener` and `TCPConnection` does not make one. The
  listener or connection makes its backend from the authority it is given. A
  class passed as the `TCP` type argument gets a `TCPBackendAuth` in its
  constructor from the listener or connection. So a holder of `TCPListenAuth`,
  `TCPConnectAuth` or `TCPServerAuth` can get one: it passes its own class as
  the type argument.
  """
  new create(from: (AmbientAuth | NetAuth | TCPAuth)) =>
    None

  new _derive(from: (TCPListenAuth | TCPConnectAuth | TCPServerAuth)) =>
    None

primitive UDPBackendAuth
  """
  Authority to make a `UDPBackend` or a `ConnectedUDPBackend`, such as
  `UDPRuntimeBackend` or `ConnectedUDPRuntimeBackend`. A UDP backend works on
  the descriptor number it is given. The holder can bind. It can also send
  on, connect, or close any descriptor the program has open. A holder of
  `UDPAuth` can do the same, because it can make a `UDPBackendAuth`.

  Made from `AmbientAuth`, `NetAuth`, or `UDPAuth`. Passed to the constructor
  of a `UDPBackend` or a `ConnectedUDPBackend`.

  A program that uses `UDPSocket` and `ConnectedUDPSocket` does not make one.
  The socket makes its backend from the `UDPAuth` it is given. A class passed
  as the `UDP` type argument gets a `UDPBackendAuth` in its constructor from
  the socket.
  """
  new create(from: (AmbientAuth | NetAuth | UDPAuth)) =>
    None

primitive AsioBackendAuth
  """
  Authority to make an `AsioBackend`, such as `RuntimeAsio`. An ASIO backend
  subscribes the calling actor to readiness events for the descriptor number
  it is given, and to timers. The descriptor can be one that another actor's
  socket uses. The holder can then stop that socket from getting its events.

  Made from `AmbientAuth`, `NetAuth`, `TCPAuth` or `UDPAuth`. Passed to the
  constructor of an `AsioBackend`.

  A program that uses `TCPListener` and `TCPConnection` does not make one. The
  listener or connection makes its backend from the authority it is given. A
  class passed as the `Asio` type argument gets an `AsioBackendAuth` in its
  constructor from the listener or connection. So a holder of `TCPListenAuth`,
  `TCPConnectAuth` or `TCPServerAuth` can get one: it passes its own class as
  the type argument.
  """
  new create(from: (AmbientAuth | NetAuth | TCPAuth | UDPAuth)) =>
    None

  new _derive(from: (TCPListenAuth | TCPConnectAuth | TCPServerAuth)) =>
    None
