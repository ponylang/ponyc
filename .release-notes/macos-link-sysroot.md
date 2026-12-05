## Use `--sysroot` for the macOS link

When you built a macOS program with `--sysroot`, ponyc compiled C shims against the headers of the SDK that `--sysroot` named, but linked the program against the default SDK (the one `xcrun` reports, or the CommandLineTools SDK). The C shim compile and the link now both use the `--sysroot` SDK.

A `--sysroot` for a macOS target must now contain both `usr/lib` and `usr/include`. If it does not, ponyc reports an error that names the missing directory.
