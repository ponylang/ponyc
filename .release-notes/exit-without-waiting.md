## Stop Pony programs from waiting up to a second to exit

A Pony program waited at exit for runtime threads that were sleeping, and nothing cut those sleeps short. The tracing thread, which every program started whether or not it traced anything, slept for up to 640 ms. The pinned actor thread and idle scheduler threads slept for up to 500 ms. A program that finished its work in 80 ms could take 300 ms to exit, and one that ran for a third of a second took more than a second.

Idle runtime threads now sleep on a wait that another thread can end. Termination, a request to pick up new work, a quiescence check and a pinned actor becoming runnable each wake the thread they're for. The tracing thread starts only when tracing is on, either from the command line or the first time the tracing API turns a category on. A program now exits within a few milliseconds of finishing its work. On macOS older than 14.4 the threads still sleep their full time, because the wait they need arrived in 14.4.

Idle scheduler threads also pick up new work sooner. Before, a burst of work after a quiet stretch could wait up to 500 ms for a parked scheduler thread to notice it, and work for a pinned actor waited the same way on the pinned actor thread.
