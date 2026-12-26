## Fix a TCP client using a full CPU core after a dual-stack connect

A TCP client in the `net` package that connects to a host name tries all of the host's addresses at the same time, and uses the first one that connects. The other attempts were left running. If an address never answered, such as an IPv6 address on a network without working IPv6, its attempt ran until the operating system gave up. On Linux that takes about two minutes.

Until then, a graceful close couldn't finish. When the server closed a TLS connection, the client used a full CPU core. When the client called `close()`, the server wasn't told that the connection had closed.

This also affected `http_client`.

The other attempts are now cancelled as soon as one address connects.
