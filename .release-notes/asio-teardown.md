## Fix a use-after-free when a Pony program exits

On Linux and Windows, a program could use memory the runtime had already freed as the program exited. On Linux, the runtime could also write 8 bytes to a file descriptor it had closed, which a file or socket could be using by then. This could happen when the runtime's I/O thread woke for another reason, such as a timer or a signal, just as the runtime was stopping it.
