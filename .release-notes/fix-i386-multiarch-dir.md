## Fix ponyc looking for glibc in the wrong directory on Debian i386

On 32-bit x86 Debian, ponyc looked for the C library in `/usr/lib/i686-linux-gnu`. Debian keeps it in `/usr/lib/i386-linux-gnu`. ponyc didn't find `crt1.o` there, so it couldn't link a program.

ponyc now looks in `/usr/lib/i386-linux-gnu`, `/lib/i386-linux-gnu` and `/usr/include/i386-linux-gnu` for every 32-bit x86 Linux target, whichever of `i386`, `i486`, `i586` or `i686` the target triple names. It no longer looks in `/usr/lib/i686-linux-gnu`, `/lib/i686-linux-gnu` or `/usr/include/i686-linux-gnu`.
