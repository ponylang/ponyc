# ponyc

<!-- contributor-only -->
## Contributing with an AI assistant

Load the `pony-skills` skill when you start work on this project. Use the Pony skills it identifies for your task.

Read [CONTRIBUTING.md](CONTRIBUTING.md).
<!-- /contributor-only -->

## Design decisions

Use [the design guide](design/README.md) when making design decisions. You need explicit maintainer permission to add, edit, or remove a document in `design/`. If a principle or an implication is missing, propose it to a maintainer and give the concrete case that prompted it.

## Building

The build uses CMake presets. See [BUILD.md](BUILD.md) for platform-specific instructions and build options.

Build ponyc in debug mode:

```bash
cmake --build --preset debug
```

The output goes in `build/debug`. Use `--preset release` for a release build. The vendored LLVM libraries must be built first with `cmake -P lib/build-libs.cmake` — this only needs to run once (or when the LLVM submodule changes).

### Nix and NixOS

Use `nix develop --no-update-lock-file`, then build as an unprivileged user. Use GCC overrides for both build stages; the Unix preset's default Clang cannot find static `libstdc++.a` in this environment:

```bash
git submodule update --init lib/llvm/src
export CMAKE_BUILD_PARALLEL_LEVEL=2
cmake -DJOBS=2 -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ -P lib/build-libs.cmake
cmake --preset x86-64-debug -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
cmake --build --preset x86-64-debug
```

Use `x86-64-debug` for the commands in [Running tests](CONTRIBUTING.md#running-tests), or `x86-64-release` for release builds. CMake configuration directories are `build/build_x86-64-debug` and `build/build_x86-64-release`; binaries still go in `build/debug` and `build/release`. Limit parallelism to available memory and provide swap or more RAM for optimized stdlib compilation. See [Nix contributor builds](BUILD.md#contributor-builds) for both Pony code generation modes, tool tests, package checks, and lock updates.

## Testing

### Test environment variables

Three environment variables control Pony compilation features at test time:

- `PONY_DEBUG=1` — compile Pony sources with `-d` (debug codegen)
- `PONY_THIN_LTO=1` — compile Pony sources with `--thin-lto`
- `PONY_CHECKTREE=1` — compile each full-program test with `--checktree` (inherit-programs always uses it)

`PONY_DEBUG` and `PONY_THIN_LTO` apply to stdlib tests, full-program tests, examples, and tool builds. Set them as command-line prefixes (`PONY_DEBUG=1 ctest ...`) or `export` them. CI runs tests in both codegen modes — the first `ctest` pass sets `PONY_DEBUG=1`, the second runs only the Pony-compilation tests (`stdlib`, `full-programs`, `inherit-programs`) without it. PR builds run only debug codegen; release-mode-checks, weekly-checks, tier-3, and rolling-releases run both.

### Mutation report schema

Validate reports against the pinned Stryker schema after running `mutation-reports`:

```bash
python3 -m pip install --target build/mutation-schema jsonschema==4.26.0
PYTHONPATH=build/mutation-schema python3 test/mutation-reports/check_reports.py --schema --fixture build/debug/mutation-reports/report-fixture --runner build/debug/pony-mutate
```

### Per-module stdlib tests

A single module's tests can be compiled and run without rebuilding the full stdlib suite:

```bash
cd build/debug && ./ponyc -b stdlib --checktree -Dopenssl_3.0.x --pic ../../packages/collections
./stdlib --sequential
```

To compile with debug codegen, add `-d`: `./ponyc -d -b stdlib ...`. To compile with thin LTO, add `--thin-lto`.

The SSL flag must match the installed SSL library: `-Dopenssl_3.0.x` for OpenSSL 3.x, `-Dopenssl_1.1.x` for OpenSSL 1.1.x, `-Dlibressl` for LibreSSL. CMake detects this automatically for `ctest` runs; the manual command needs it explicitly.

### Linting tool source

Run the `pony-lint` binary (built by a normal `cmake --build --preset debug`) against a tool's directory:

```bash
cd build/debug && PONYPATH=../../tools/lib/ponylang/pony_compiler ./pony-lint ../../tools/pony-lint/
```

The same works for `../../tools/pony-lsp/`, `../../tools/pony-doc/`, `../../tools/pony-dep/`, `../../tools/pony-agent-server/`, and `../../tools/pony-mutate/`.

### Mutation testing

The compiler supports mutation testing via `--mutate`. This instruments operators and function returns so each can be replaced at runtime by setting `PONY_MUTANT_ID=<n>`. A `.mutants.json` info file lists every instrumented site. `--mutate-operators` and `--mutate-scope` narrow what gets instrumented; see `ponyc --help`.

Use [mutation category annotations](examples/testing/mutation_annotations/README.md) to control instrumentation on types and methods.

The `pony-mutate` tool (built by a normal `cmake --build --preset debug`) automates running all mutants:

```bash
cd build/debug && ./pony-mutate ./my-test-binary
```

## Opening PRs

Before opening a PR, verify:

- **Debug build succeeds** (if compiled code was changed): `cmake --build --preset debug` completes without errors.
- **Relevant tests pass locally**: Run the tests that cover your change. See [Running tests](CONTRIBUTING.md#running-tests).
- **pony-lint passes** (if Pony source was changed): Lint any Pony code you touched. See "Linting tool source" above for the command.
- **Grammar validation passes** (if the parser or `pony.g` was changed): `ctest --preset debug -R validate-grammar`.
- **Release notes updated** (if the change is user-facing): Load the `pony-release-notes` skill for what needs updating and how.

## Adding threads or locks

Never add a mutex or a new thread unless the idea came from the human operator or a committer expressly approved it. Pony's runtime is built on a deliberate concurrency model, and adding either is an architectural decision, not an implementation detail. If a change looks like it needs one, stop and raise it rather than writing it.

## Declaring runtime FFI functions on Windows

On the Windows MSVC build, libponyrt's `.c` files compile as C++ (`src/libponyrt/CMakeLists.txt` sets `LANGUAGE CXX` on them). A `PONY_API` function whose definition is not inside a `PONY_EXTERN_C_BEGIN`/`PONY_EXTERN_C_END` region gets a C++-mangled symbol, which the stdlib FFI — referencing the plain C name — can't resolve at link (`lld-link: undefined symbol`). Linux, macOS, and BSD compile `.c` as C, so the failure is Windows-only and won't show up in a local build there. Every runtime `.c` already wraps its definitions in that region (see `lang/stat.c`, `lang/socket.c`); put any new `PONY_API` function inside it. To check a symbol's linkage, run `dumpbin /SYMBOLS <lib> | findstr <name>` from a vcvars64 shell: a C-linkage function shows the plain name, a mangled one shows the C++ form.

## Dispatching workflows on a branch

`gh workflow run <workflow> --ref <branch> -f ref=<branch>` — both flags are needed. `--ref` selects which branch the workflow YAML is read from; `-f ref=` sets the `inputs.ref` that the checkout step uses. Without `-f ref=`, the job checks out main regardless of `--ref`.
