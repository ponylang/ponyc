## Fix a child process getting no stdin when your program had closed its own stdin

A child process that you started with `StartProcess` got no stdin if your program had closed its own stdin, file descriptor 0, before it started the child. A read from stdin in the child failed with "Bad file descriptor", and the data that you wrote to the child through its `ProcessMonitor` didn't arrive.

Now the child gets its stdin pipe even when your program has closed its own stdin.
