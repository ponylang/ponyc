## Fix `http_client` missing a response to a request that is still being sent

A server can respond before it has read all of a request, for example to reject a large upload. If it then stopped reading, `http_client` didn't deliver the response. The client waited for the server to read the rest of the request, and a program with a deadline saw a timeout instead of the server's answer.

`http_client` now keeps reading while it sends, so it can deliver the response while part of the request is still unsent.

- If you close the connection then, the unsent part of the request is dropped. That's also the case if the server responds early but still wants the rest.
- If you send the next request on the same connection, it's sent after the rest of the first one. If the connection closes before that, the next request isn't sent and `on_closed()` is called.
- `RedirectFollower` follows such an early redirect on a new connection. A timer that you set with `set_timer()` ends with the old connection.

This also fixes some calls that `http_client` made in the wrong order or too often:

- If the server ended a response by closing the connection, and you called `send_request()` in `on_response_complete()`, `on_closed()` was called twice.
- If you called `close()` in `on_response()` or `on_body_chunk()`, `on_response_complete()` could still be called after `on_closed()`.
- If you called `close()` in `on_closed()`, `on_closed()` was called again, without end.
- If a connection closed in the middle of a redirect response, `RedirectFollower` didn't call `on_closed()`.
- If `RedirectFollower.send_request()` returned `ResponsePending`, a redirect could be decided from the request that was refused.
