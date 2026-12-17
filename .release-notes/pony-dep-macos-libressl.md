## Fix pony-dep not starting on macOS without Homebrew's OpenSSL

The `pony-dep` in the macOS releases loaded OpenSSL from Homebrew's directory. On a Mac without Homebrew's `openssl@3`, it failed to start with a "Library not loaded" error.

`pony-dep` now has its TLS library built in, and runs on every macOS version that ponyc supports.
