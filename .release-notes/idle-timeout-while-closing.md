## Fix a closing TCP connection ignoring its idle timeout or using a full CPU

A `TCPConnection` that is closing still sends the data that it has, and then waits for the peer to close its side. `close()` cancelled the idle timeout. So a peer that stopped reading, or that never closed, could keep the connection in that state for as long as it liked, and your program wasn't told. The same happened without a call to `close()`, if the peer of a TLS connection sent `close_notify`. If that peer also closed its side for sending while the connection still had data to send, the connection used a full CPU until the peer went away.

The connection now waits without using the CPU, and the idle timeout keeps running. If nothing is sent or received for that long while the connection closes, you get `_on_idle_timeout()`, and then the connection hard closes and you get `_on_closed()`. This also goes for `HTTPClientConnection`, which has an idle timeout of 60 seconds if you don't set one.

A peer that still reads, even if it's slow, gets all of the data. To give it more time without any progress, call `idle_timeout()` in the callback or after `close()`, with a longer duration, or with `None` to wait without a limit.

A peer that keeps sending you something can still keep a closing connection open, because that resets the timer. So can every peer if there's no idle timeout, which is the default for a `TCPConnection`.
