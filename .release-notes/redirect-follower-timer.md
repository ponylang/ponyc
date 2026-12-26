## Fix `RedirectFollower` losing a timer when it moves to a new connection

You can put a deadline on a request with `set_timer()`. If a redirect needed a new connection, for example because it was to another server, `RedirectFollower` closed the old connection, and the timer was gone. If the new server didn't answer, the deadline never fired.

The timer now goes on with the new connection for the time that's left, and its token stays valid. It can't fire while the new connection is being opened. If its time is over by then, it fires when the connection is open.
