## Fix macOS programs killed when they start a process while they make their first request for random bytes

On macOS, the kernel could kill a Pony program with SIGKILL when one actor started a process with `StartProcess` at the same moment another actor made the program's first request for random bytes, for example through `RandBytes` or TLS. The runtime now sets up the system's random number generator when the program starts, before it starts any thread, so starting a process can no longer race with that first request.
