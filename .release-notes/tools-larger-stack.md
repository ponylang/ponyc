## Fix pony-lint, pony-lsp, and other tools crashing on deeply nested expressions

`pony-lint`, `pony-lsp`, `pony-agent-server`, `pony-doc`, and `pony-dep` ran out of stack on deeply nested expressions, such as a number inside thousands of parentheses, and crashed.

These tools now handle much deeper nesting. To do that, they reserve up to 256 MB of address space for the stack of each of their threads. Except on Windows, they reserve less if that would take too much of the memory that a tool can use, for example under a low `ulimit -v`. If a tool runs out of memory under such a limit, raise the limit or run the tool with `--ponymaxthreads 1`.
