## Fix memory that `pony-lsp` lost each time it compiled

`pony-lsp` compiles your program again and again while you work, and each time it lost some memory that it never got back. The bigger the program, the more it lost. For a program the size of the standard library's `files` package, that was about 15 MB for each compile.

`pony-lsp` now frees that memory. Its memory use can still grow while it runs, but more slowly.
