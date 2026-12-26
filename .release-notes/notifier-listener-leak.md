## Fix `TCPListener` in `net/notifier` keeping closed connections in memory

A `TCPListener` from `net/notifier` kept every connection that it accepted in memory until the listener closed. So the memory use of a server grew with each connection. In a test on Linux with short connections, that was about 11 KiB for each. A listener now releases each connection when that connection closes or fails to start.

If you close the listener in `on_connected()`, it now also closes the connection that `on_connected()` was called for. That connection stayed open before.
