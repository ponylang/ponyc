primitive SendRequestOK
  """
  Request was serialized and sent successfully.
  """

primitive SendRequestQueued
  """
  The request waits, because an earlier request isn't completely sent yet. It is
  sent after that one. If the connection closes first, `on_closed()` is called.
  """

primitive ConnectionClosed
  """
  The connection is not open, a send failed and the connection was closed, or
  the last response on the connection has just arrived. In the last case,
  `on_closed()` comes next.
  """

primitive ResponsePending
  """
  A response to a previous request is still in progress.
  """

type SendRequestError is (ConnectionClosed | ResponsePending)
  """Error returned by `send_request()` when the request cannot be sent."""

type SendRequestResult is
  (SendRequestOK | SendRequestQueued | SendRequestError)
  """
  Result of `send_request()`: the request was sent, it waits, or an error.
  """
