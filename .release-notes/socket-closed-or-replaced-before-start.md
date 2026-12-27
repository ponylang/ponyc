## Fix listeners and UDP sockets that are closed or replaced before they start

If an actor got `dispose()` before its `TCPListener` had started to listen, the `dispose()` had no effect. The listener then started to listen, and the program didn't end unless the actor was disposed again. Such a listener now never starts to listen, and its actor gets no callback for it. `UDPSocket` and `ConnectedUDPSocket` already worked like this.

If an actor replaced its `TCPListener`, `UDPSocket` or `ConnectedUDPSocket` before it had started, the new one opened two sockets, and one of them stayed open until the program was killed. If the replacement was a `none()` placeholder, the program aborted. Now the new one starts once, and a placeholder doesn't start.

Closing a `TCPListener.none()` placeholder also aborted the program. That does nothing now.
