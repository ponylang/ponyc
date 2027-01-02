# Developing ponyc

## Running tests

Prefer to test your change locally. If you need a different environment, try a virtual machine or a container. For example, if your change could break the build with musl, try building it in a local Alpine Linux container.

Configure and build ponyc for your platform as described in [BUILD.md](BUILD.md). The examples below use the `debug` preset. Substitute the preset you used for your build.

List the tests available in your build.

```bash
ctest --preset debug -N
```

Use `-R` to select tests by name. This example runs just the standard library test suite.

```bash
ctest --preset debug -R "^stdlib$"
```

The `stdlib` test compiles the whole standard library as one program. The `stdlib-per-package` test runs the same tests, but it compiles each package that `packages/stdlib/_test.pony` registers as its own program. Each of these compiles needs about half the peak memory of the `stdlib` compile. The `stdlib-per-package` test has no label. A `ctest` run with no `-R` or `-L` includes it.

```bash
ctest --preset debug -R "^stdlib-per-package$"
```

Use `-L` to select tests by label. This example runs the core tests.

```bash
ctest --preset debug -L ci-core
```

The compiler's unit tests are divided over the tests `libponyc.tests-1` to `libponyc.tests-8`. Add `-j 4` to run four of them at the same time. Each one needs up to 2 GB of memory in a debug build.

```bash
ctest --preset debug -j 4 -R "^libponyc.tests-"
```

The `frontend-programs` test has the `frontend` label: its programs' results don't change with the target. Add `-LE frontend` to leave it out. Many scheduled CI jobs do this. [test/frontend-programs/README.md](test/frontend-programs/README.md) says which programs belong in that test.

To run the tool tests, first build the tools and their test binaries.

```bash
cmake --build --preset debug --target tools tool-tests
ctest --preset debug -L tools
```

Each tool test has a check, `<name>-binary-is-current`, that `ctest` runs before it. A `tool-stack-<tool>` test runs the tool itself, so its check is `<tool>-binary-is-current`. For `tool-stack-low-memory`, it's `pony-lint-binary-is-current`. The check fails when the binary is missing, when one of its inputs no longer exists, or when the binary is older than an input. The inputs include the tool's sources, the shared tool libraries under `tools/lib`, the standard library under `packages/`, the compiler binaries (`ponyc`, `ponyc-compiler` and `ponylink`), `cmake/BuildPonyBinary.cmake`, and the ponyc arguments file and inputs file that the build generates. The check's failure message gives the command to build the binary. When the check fails, `ctest` doesn't run the tool test. To leave a tool test out of a run with `-E`, also leave out its check, for example `-E '^pony-compiler-tests(-binary-is-current)?$'`.

A change to a `.pony` file under `packages/` makes all tools and tool tests out of date, even if they don't use that package. The default build rebuilds the tools. Use the `tool-tests` target to rebuild the tool tests.

To leave the tools out of the default build, configure with `-DPONY_TOOLS_IN_DEFAULT_BUILD=OFF`. The `tools` target still builds them. `cmake --install`, the `tool-stack-*` tests, and the mutation tests that run `pony-mutate` fail when the tools aren't built.

### Test environment variables

Use these variables to change how ponyc compiles Pony code during a test or tool build. Set a variable to `1` to enable it. Unset it to use the default for that test or build.

* `PONY_DEBUG=1` enables debug code generation (`-d`).
* `PONY_THIN_LTO=1` enables thin link-time optimization (`--thin-lto`).
* `PONY_CHECKTREE=1` adds `--checktree` when compiling the `full-programs` tests. The `frontend-programs` tests always use `--checktree`.

Both `PONY_DEBUG` and `PONY_THIN_LTO` apply when CTest compiles the `stdlib`, `stdlib-per-package`, `full-programs`, `frontend-programs`, and `examples` suites or the `mutation-reports` fixture. The `midbehavior-gc` test also uses `PONY_THIN_LTO`. It compiles its test program with both debug and release code generation. The `noalloc-link` test ignores both variables. It compiles its test programs with release code generation and both full and thin link-time optimization, and it also compiles the accepted programs with debug code generation. It skips thin link-time optimization for `accepted-branch-objects` and `accepted-dead-cases`, which [ThinLTO rejects](https://github.com/ponylang/ponyc/issues/9792).

For tools and their test binaries, set `PONY_DEBUG` and `PONY_THIN_LTO` as needed on the build command. Changing these variables alone does not trigger a rebuild. To change the flags for an up-to-date binary, remove that binary and rebuild it.

For example, run this command from the repository root in a Unix shell to compile the mutation report fixture with debug code generation and run its tests.

```bash
PONY_DEBUG=1 ctest --preset debug -R '^mutation-reports$'
```

### Run one standard library package’s tests

If a package has its own test `Main`, you can compile and run its tests directly. This example runs the `collections` tests on Unix with the `debug` build and OpenSSL 4.x.

Use the flag that CMake prints next to `SSL for stdlib net` when you configure ponyc. The example uses `-Dopenssl_4.0.x`. Other builds use `-Dopenssl_3.0.x` for OpenSSL 3.x, `-Dopenssl_1.1.x` for OpenSSL 1.1.x, or `-Dlibressl` for LibreSSL. If your package links against SSL in a nonstandard location, add the SSL library directory to `PONYPATH` before compiling. CTest sets the flag and library path automatically.

Run both commands from the repository root.

```bash
./build/debug/ponyc -o build/debug -b collections-tests --checktree -Dopenssl_4.0.x --pic packages/collections
./build/debug/collections-tests --sequential
```

For another package, replace `packages/collections` with its path. The name after `-b` is the executable to run in `build/debug`.

Add `-d` to the `ponyc` command for debug code generation or `--thin-lto` for thin LTO.

### Mutation testing

To check which changes a test detects, compile the test program with `--mutate`, then run `pony-mutate` on the resulting binary. From the repository root, try this with the mutation runtime test. The scope limits mutations to its `main.pony` file.

```bash
./build/debug/ponyc --mutate --mutate-scope=main.pony -o build/debug -b mutation-tests test/mutation-runtime
./build/debug/pony-mutate --workers=2 ./build/debug/mutation-tests
```

Some mutants survive in this example, so `pony-mutate` exits with status 1. A surviving mutant means the test still passes with that change.

See `./build/debug/ponyc --help` for mutation options. The [mutation category annotations example](examples/testing/mutation_annotations/README.md) shows how to select mutations for individual types and methods.

## Grammar Changes

Build ponyc, then run the commands below from the repository root. The examples use the Unix `debug` preset. Use the compiler path and test preset for your build.

If you change the language grammar, regenerate `pony.g` with the compiler you just built.

```bash
./build/debug/ponyc --antlr > pony.g
```

Whenever you change the parser or `pony.g`, check that the grammar generated by the compiler matches `pony.g`.

```bash
ctest --preset debug -R validate-grammar
```

## Source Code Coverage of Ponyc

To get C code coverage information for test runs or for calling ponyc, configure a debug build with `use=coverage`: `cmake --preset debug -DPONY_USES=coverage`. This works with both *clang* (the preset default) and *gcc*; to build with gcc, override the compiler: `cmake --preset debug -DPONY_USES=coverage -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++`.

### Using gcc and lcov

* Compile ponyc with `use=coverage config=debug` and environment variables `CC=gcc CXX=g++`
* Run ponyc or the test suite from `build/debug-coverage`
* generate the html coverage report:

  ```bash
  # generate coverage report
  lcov --directory .build/debug-coverage/obj –zerocounters
  lcov --directory .build/debug-coverage/obj --capture --output-file ponyc.info
  genhtml -o build/debug-coverage/coverage ponyc.info
  ```

* open the html report at `build/debug-coverage/coverage/index.html`

### Using clang and llvm-cov

* Compile ponyc with `use=coverage config=debug` and environment variables `CC=clang CXX=clang++`
* Run ponyc or the test suite from `build/debug-coverage` with environment variable: `LLVM_PROFILE_FILE="$PWD/coverage-%p.profraw"`. `%p` gives each process its own file
* generate coverage data:

  ```bash
  llvm-profdata merge -sparse -output=build/debug-coverage/coverage.profdata build/debug-coverage/coverage-*.profraw
  ```

* show coverage data (only for `lexer.c` in this case):

  ```bash
  llvm-cov show ./build/debug-coverage/libponyc.tests -instr-profile=./build/debug-coverage/coverage.profdata src/libponyc/ast/lexer.c
  ```
