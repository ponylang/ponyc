use uri = "uri"

interface ref RedirectConnectionFactory
  """
  Creates an HTTPClientConnection to a redirect target. Called by
  RedirectFollower on cross-origin redirects, and on same-origin redirects that
  arrive while the connection is throttled or whose response is the last one on
  the connection. Other same-origin redirects reuse the existing connection.
  """
  fun ref apply(target: uri.URI val): HTTPClientConnection
    """
    Return a new connection to `target`.
    """
