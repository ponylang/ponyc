## Stop the LLVM target triple warning with a darwin `--triple`

When you compiled with a darwin target triple, such as `--triple arm64-apple-darwin22.0.0`, LLVM printed a "Linking two modules of different target triples" warning on every compile that merged the runtime bitcode. The runtime and the program are built for compatible macOS versions, so the warning was noise. ponyc no longer prints it.
