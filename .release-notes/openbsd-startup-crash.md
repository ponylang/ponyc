## Fix programs crashing at startup on OpenBSD on recent CPUs

On x86-64 OpenBSD, a program could stop with an illegal instruction error, usually before it ran any Pony code. It happened on CPUs that have Intel's indirect branch tracking, to two kinds of program:

- Programs with a C file in one of their packages. With `--static`, only the ones in which C code calls a function in that file through a pointer, such as a comparison function for `qsort`.
- Most programs that you compiled with `--thin-lto`.

OpenBSD turns this CPU feature on for each program, so all of a program's code has to be made for it. `ponyc` now does that for Pony code and for C files.
