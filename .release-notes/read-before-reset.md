## Fix losing data that a peer sent before it reset a TCP connection

If a peer sent data and then reset the connection while your program was still sending, you could get `_on_closed()` without the data, although it had arrived. An HTTP server that rejects an upload can do that: it sends its response and closes the connection without reading the rest. A program that sends in small steps lost the response nearly every time.

After a send fails, you now get the data that's still there with `_on_received()`, and then `_on_closed()`. That means that `_on_closed()` usually doesn't come from inside your call to `send()` anymore, but shortly after it. In between, `send()` returns `SendErrorNotConnected`. If the connection is muted, it still closes right away. If you mute it before you have all of the data, it closes then, and you don't get the rest.

This needs an operating system that keeps the data after a reset, as Linux does.
