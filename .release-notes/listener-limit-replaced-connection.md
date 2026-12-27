## Fix TCPListener counting replaced connections against its limit forever

A `TCPListener` stops accepting when the number of its open connections reaches its `limit`, which is 100,000 if you don't set one. If a server actor replaced its `TCPConnection` before `_on_closed` arrived for it, for example with `TCPConnection.none()`, the listener counted the old connection forever. After enough of those, it didn't accept clients any more.

The listener now stops counting a connection that its actor has replaced. A listener at its limit checks for replaced connections about every second. With 2,000 or more connections it checks less often: about every 100 seconds with 100,000.

An actor that replaced its `TCPListener` had a similar problem. If a connection of the old listener closed after that, a new listener with a limit could stop accepting forever. That can't happen any more.
