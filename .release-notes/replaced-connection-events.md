## Fix a new TCP connection taking over the socket of the one it replaces

An actor can close its TCP connection and open another one right away. If the server hadn't closed the old connection yet, the new connection could take the old socket for its own. Then it was connected, but nothing arrived at the server. The program could also stop with `Unreachable code reached`, or never end.

The new connection now closes the old socket as soon as something happens on it. Data that you sent on the old connection and that wasn't delivered by then is lost. If you need it to arrive, wait for `_on_closed()` before you open the new connection.

An actor that replaced its `TCPListener` kept the program from ending, and one that replaced its UDP socket could stop it with the same error. Both are fixed too.
