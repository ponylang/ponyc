## Fix missing debug information in Windows programs

Programs compiled on Windows had no debug information for their Pony code, so a debugger couldn't show Pony source files or line numbers. The compiler also printed a warning for each package:

```text
lld-link: warning: ignoring debug info with an invalid version (0) in .\hello.main.bc
```

The debug information is now kept, and the warnings are gone.
