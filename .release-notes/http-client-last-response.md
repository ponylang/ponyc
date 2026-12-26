## Fix `http_client` using a connection that the server ended, and accepting responses it didn't ask for

A response can be the last one on its connection. A server says so with `Connection: close` or by using HTTP/1.0, and it's also the case if the request had `Connection: close`. `http_client` ignored that. If the application sent another request on the connection, it could be lost. If it didn't, the connection stayed open until the server or a timeout closed it. `RedirectFollower` had the same problem when it sent the request for a redirect on such a connection.

Also, if a server sent data while no request was pending, `http_client` took it as a response and called `on_response()`. Some proxies send a `408 Request Timeout` on an idle connection before they close it. If the data arrived together with the response before it, it could count as the response to the next request. Then each later request on that connection got the response to the one before it.

After a last response, `http_client` now closes the connection. `send_request()` returns `ConnectionClosed` in `on_response_complete()`, and `on_closed()` is called after that. The same happens if more data arrives together with the end of a response. If data arrives while no request is pending, the connection closes, unless it's only empty lines.

`RedirectFollower` now opens a new connection for a redirect if it can't use the old one. That includes a redirect whose body ends when the server closes the connection, which it couldn't follow before.
