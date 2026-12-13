## Pass the read buffer to net backend receive methods

`TCPBackend.receive`, `UDPBackend.recvfrom`, and `ConnectedUDPBackend.recvfrom` used to take a pointer and a byte count. Nothing checked the count against the memory behind the pointer, so code without FFI could make the kernel write past the end of an array. They now take the array itself, read into it, and return it. The runtime backends take the length from the array, so a receive can't write past it.

`receive` reads into the array from index `offset` to its end and returns the array with the number of bytes received. An `offset` that isn't below the array's size returns `SocketResultError` and the unchanged array. `recvfrom` reads at most the array's size and returns the array truncated to the bytes received.

Before:

```pony
fun ref receive(event: AsioEventID, buffer: Pointer[U8] tag, size: USize)
  : (SocketResult, USize)

fun ref recvfrom(event: AsioEventID, buffer: Pointer[U8] tag, size: USize)
  : (SocketResult, USize, NetAddress iso^)
```

After:

```pony
fun ref receive(event: AsioEventID, buffer: Array[U8] iso, offset: USize)
  : (SocketResult, USize, Array[U8] iso^)

fun ref recvfrom(event: AsioEventID, buffer: Array[U8] iso)
  : (SocketResult, NetAddress iso^, Array[U8] iso^)
```

If you wrote your own backend, for example a fake for tests, change these methods to the new signatures. Write into the array with `copy_from` instead of through the pointer. `copy_from` grows the array when the copy runs past its end, so limit the length to `buffer.size() - offset` for `receive` and to `buffer.size()` for `recvfrom`. A `receive` must first return `SocketResultError` when `offset` isn't below `buffer.size()`. It must leave the array's size unchanged and, on `SocketResultOk`, report at least 1 byte and no more than `buffer.size() - offset`. `TCPConnection` now closes the connection when a `receive` breaks one of these rules. A `recvfrom` must return the array truncated to the bytes it received: `UDPSocket` and `ConnectedUDPSocket` deliver the whole array it returns.
