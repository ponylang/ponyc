## Fix crashes on macOS with some stack size limits

On macOS, a Pony program could crash with a bus error if the stack size limit wasn't a multiple of 4 KB. For example, a program that recursed deeply could run with `ulimit -s 8176` and crash with `ulimit -s 8190`. With such a limit, the threads that run actors had stacks of about 512 KB, whatever the limit was.

Those threads now have stacks of the size that you set, rounded up to a whole number of memory pages. If your limit is below 512 KB and isn't a multiple of 4 KB, that means smaller stacks than before.
