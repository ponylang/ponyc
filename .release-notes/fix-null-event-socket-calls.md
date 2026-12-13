## Fix crashes when socket calls are given `AsioEvent.none()`

`RuntimeBackend.accept`, `RuntimeBackend.receive`, `RuntimeBackend.sendv`, and `recvfrom` on `UDPRuntimeBackend` and `ConnectedUDPRuntimeBackend` crashed the program when the event was `AsioEvent.none()`, such as the event a failed `listen` or `bind` returns. On Windows, the two `recvfrom` calls were already safe. Now `accept` returns `-1`. `receive` and `sendv` return `SocketResultError` with a count of 0. The two `recvfrom` calls return `SocketResultError` and an empty buffer.
