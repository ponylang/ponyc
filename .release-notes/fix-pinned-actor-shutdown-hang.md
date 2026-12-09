## Fix a hang at exit when a pinned actor receives an I/O event during shutdown

A program could hang at exit when an I/O event, such as a signal, reached one of its pinned actors as the program was exiting. One thread spun at full CPU and the process never ended. Programs built with a debug runtime failed an assertion instead.

Such a program now exits. The pinned actor does not run the behaviour for an event that arrives as the program exits.
