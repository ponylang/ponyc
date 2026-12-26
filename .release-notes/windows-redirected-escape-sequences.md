## Fix escape sequences missing from redirected output on Windows

On Windows, if you redirected the output of a program to a file or a pipe, everything that looked like an ANSI escape sequence was missing from what it wrote with `write` or `writev`. For example, `env.out.write("A\x1b[31mB")` wrote only `AB`. Bytes in binary data can look like an escape sequence too, and they were also missing.

The file or the pipe now gets these bytes. A console still shows escape sequences as colours and cursor movements. A `\n` is still written as `\r\n` on Windows.
