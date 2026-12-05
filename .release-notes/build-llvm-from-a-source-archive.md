## Build LLVM from a source archive

You can now build ponyc from a source archive or a Git checkout. The libraries build downloads the pinned LLVM release archive and verifies its SHA-256 before applying Pony’s patches. If you built the libraries before this change, rerun `cmake -P lib/build-libs.cmake` once to install the compiler-rt sources. To develop a patch or bisect LLVM, run `cmake -DPONYC_LLVM_SOURCE_DIR=/path/to/llvm-project -P lib/build-libs.cmake`.
