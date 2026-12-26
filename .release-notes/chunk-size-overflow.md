## Fix `http_client` accepting a chunked body larger than `max_body_size`

A server could send a body of any size to an `http_client` client in a chunked response, whatever the client's `max_body_size` was, by sending a very large chunk size. A client that collects the body could run out of memory. The client now reports `BodyTooLarge` for such a chunk.

Depending on how the data arrived, the client could also report `TooLarge` for a response whose headers or trailers have exactly `max_header_size` bytes, and for any response if a size limit was `USize.max_value()`. It accepts these responses now.
