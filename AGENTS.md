# ponyc

<!-- contributor-only -->
## Contributing with an AI assistant

This is a Pony project. The ponylang org maintains a set of LLM coding skills. Get set up with them before contributing:

- **Not set up yet?** Install them once:

  ```bash
  git clone https://github.com/ponylang/llm-skills.git
  cd llm-skills
  python install.py
  ```

- **Already set up?** Make sure you're on the latest. If you installed with the script above, `git pull` in the directory where you cloned `llm-skills` and the symlinked skills update automatically — if you set them up another way, refresh them however that setup expects.

See the [llm-skills README](https://github.com/ponylang/llm-skills) for details and other harnesses.

When you start working on this project, load the `pony-skills` skill — it tells your assistant which Pony skill to use for each task.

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

To run the compiler under a debugger, valgrind, or a profiler, run `build/<config>/ponyc-compiler` with the same arguments, not `ponyc`: `ponyc` is a small driver that runs `ponyc-compiler` as a child process. Run directly, `ponyc-compiler` links every package itself. To run the path `ponyc` takes for the last package, where the compiler writes a link job for the driver instead of linking, give `--link-handoff=3` as the first argument with fd 3 a pipe, for example `3> >(tr '\0' '\n' > job.txt)` in bash.

### Nix and NixOS

Use `nix develop --no-update-lock-file`, then build as an unprivileged user. Use GCC overrides for both build stages; the Unix preset's default Clang cannot find static `libstdc++.a` in this environment:

```bash
git submodule update --init lib/llvm/src
export CMAKE_BUILD_PARALLEL_LEVEL=2
cmake -DJOBS=2 -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ -P lib/build-libs.cmake
cmake --preset x86-64-debug -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
cmake --build --preset x86-64-debug
```

Use `x86-64-debug` for the test commands below, or `x86-64-release` for release builds. CMake configuration directories are `build/build_x86-64-debug` and `build/build_x86-64-release`; binaries still go in `build/debug` and `build/release`. Limit parallelism to available memory and provide swap or more RAM for optimized stdlib compilation. See [Nix contributor builds](BUILD.md#contributor-builds) for both Pony code generation modes, tool tests, package checks, and lock updates.

## Testing

Tests are registered with ctest and grouped by label. Two labels matter:

- **`ci-core`** — built by a normal `cmake --build --preset debug`.
- **`tools`** — **not** built by a normal `cmake --build --preset debug`. The self-hosted tool test suites: pony-compiler, pony-lsp, pony-lint, pony-doc, pony-dep, and pony-agent-server.

### Core tests (ci-core)

Run the full core suite:

```bash
ctest --preset debug -L ci-core
```

Three environment variables control Pony compilation features at test time:

- `PONY_DEBUG=1` — compile Pony sources with `-d` (debug codegen)
- `PONY_THIN_LTO=1` — compile Pony sources with `--thin-lto`
- `PONY_CHECKTREE=1` — compile each full-program test with `--checktree` (inherit-programs always uses it)

`PONY_DEBUG` and `PONY_THIN_LTO` apply to stdlib tests, full-program tests, examples, and tool builds. Set them as command-line prefixes (`PONY_DEBUG=1 ctest ...`) or `export` them. CI runs tests in both codegen modes — the first `ctest` pass sets `PONY_DEBUG=1`, the second runs only the Pony-compilation tests (`stdlib`, `full-programs`, `inherit-programs`) without it. PR builds run only debug codegen; release-mode-checks, weekly-checks, tier-3, and rolling-releases run both.

Run individual tests by name:

- `ctest --preset debug -R libponyc.tests` — compiler C/C++ unit tests (GTest)
- `ctest --preset debug -R libponyrt.tests` — runtime C/C++ unit tests (GTest)
- `ctest --preset debug -R midbehavior-gc` — mid-behavior GC integration tests; always builds both debug and optimized Pony code
- `ctest --preset debug -R stdlib` — stdlib test suite
- `ctest --preset debug -R full-programs` — compile-and-run integration tests
- `ctest --preset debug -R inherit-programs` — compile-and-run programs about methods inherited from traits and interfaces; each checks its output or its compile errors
- `ctest --preset debug -R validate-grammar` — checks `pony.g` against the compiler
- `ctest --preset debug -R link-handoff` — how each package's link reaches ponylink (from the compiler or the driver), and ponylink's cleanup (POSIX)
- `ctest --preset debug -R ponyc-driver` — the `ponyc` driver program
- `ctest --preset debug -R examples` — compiles all examples (not part of `ci-core`; runs locally and in the weekly `build-examples.yml` workflow)
- `ctest --preset debug -R mutation-runtime` — compiles a test program with `--mutate`, runs baseline and mutant execution
- `ctest --preset debug -R mutation-monomorphization` — checks generic mutant sharing, replacement coverage, and that a trait default has one set of mutants for all its providers
- `ctest --preset debug -R mutation-inherited-default` — checks that a closure written in a trait default has one set of mutants, which `\nomutate\` on a declaration without code does not exclude
- `ctest --preset debug -R mutation-object-literal-providing-its-trait` — checks the mutants listed for an object literal in a trait method that provides that same trait
- `ctest --preset debug -R mutation-baseline-fail` — verifies pony-mutate reports the command, environment and output of a baseline run that fails
- `ctest --preset debug -R mutation-string` — checks String return replacement across capabilities with debug and release codegen
- `ctest --preset debug -R mutation-runner` — end-to-end test of the `pony-mutate` runner tool (scope filtering, operator filtering, terminal report)
- `ctest --preset debug -R mutation-reports` — controlled reporter output and CLI report-file tests (requires Python 3)
- `ctest --preset debug -R mutation-scope-check` — verifies `--mutate-scope` rejects file patterns that match no source file
- `ctest --preset debug -R mutation-spawn-error` — verifies pony-mutate exits 2 when workers cannot spawn the mutant binary

Validate reports against the pinned Stryker schema after running `mutation-reports`:

```bash
python3 -m pip install --target build/mutation-schema jsonschema==4.26.0
PYTHONPATH=build/mutation-schema python3 test/mutation-reports/check_reports.py --schema --fixture build/debug/mutation-reports/report-fixture --runner build/debug/pony-mutate
```

#### Per-module stdlib tests

A single module's tests can be compiled and run without rebuilding the full stdlib suite:

```bash
cd build/debug && ./ponyc -b stdlib --checktree -Dopenssl_3.0.x --pic ../../packages/collections
./stdlib --sequential
```

To compile with debug codegen, add `-d`: `./ponyc -d -b stdlib ...`. To compile with thin LTO, add `--thin-lto`.

The SSL flag must match the installed SSL library: `-Dopenssl_3.0.x` for OpenSSL 3.x, `-Dopenssl_1.1.x` for OpenSSL 1.1.x, `-Dlibressl` for LibreSSL. CMake detects this automatically for `ctest` runs; the manual command needs it explicitly.

### Tool tests

Tool test binaries must be built explicitly before running. Build one target, then run through ctest:

- `cmake --build --preset debug --target pony-compiler-tests && ctest --preset debug -R pony-compiler-tests`
- `cmake --build --preset debug --target pony-lsp-tests && ctest --preset debug -R pony-lsp-tests`
- `cmake --build --preset debug --target pony-lint-tests && ctest --preset debug -R pony-lint-tests`
- `cmake --build --preset debug --target pony-doc-tests && ctest --preset debug -R pony-doc-tests`
- `cmake --build --preset debug --target pony-dep-tests && ctest --preset debug -R pony-dep-tests`
- `cmake --build --preset debug --target pony-agent-server-tests && ctest --preset debug -R pony-agent-server-tests`

Build all tool test binaries at once with `cmake --build --preset debug --target tool-tests`, then run them with `ctest --preset debug -L tools`.

The first build of a tool test binary compiles from Pony source (~60s); the binary is not recompiled when nothing under its source tree changed. On Windows, use the `windows-x86-64-debug` preset the same way.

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
- **Relevant tests pass locally**: Run the tests that cover your change — see the Testing section above for the right commands. Don't skip a test suite because "CI will catch it."
- **pony-lint passes** (if Pony source was changed): Lint any Pony code you touched. See "Linting tool source" above for the command.
- **Grammar validation passes** (if the parser or `pony.g` was changed): `ctest --preset debug -R validate-grammar`.
- **Release notes updated** (if the change is user-facing): Load the `pony-release-notes` skill for what needs updating and how.

## Adding threads or locks

Never add a mutex or a new thread unless the idea came from the human operator or a committer expressly approved it. Pony's runtime is built on a deliberate concurrency model, and adding either is an architectural decision, not an implementation detail. If a change looks like it needs one, stop and raise it rather than writing it.

## Declaring runtime FFI functions on Windows

On the Windows MSVC build, libponyrt's `.c` files compile as C++ (`src/libponyrt/CMakeLists.txt` sets `LANGUAGE CXX` on them). A `PONY_API` function whose definition is not inside a `PONY_EXTERN_C_BEGIN`/`PONY_EXTERN_C_END` region gets a C++-mangled symbol, which the stdlib FFI — referencing the plain C name — can't resolve at link (`lld-link: undefined symbol`). Linux, macOS, and BSD compile `.c` as C, so the failure is Windows-only and won't show up in a local build there. Every runtime `.c` already wraps its definitions in that region (see `lang/stat.c`, `lang/socket.c`); put any new `PONY_API` function inside it. To check a symbol's linkage, run `dumpbin /SYMBOLS <lib> | findstr <name>` from a vcvars64 shell: a C-linkage function shows the plain name, a mangled one shows the C++ form.

## Dispatching workflows on a branch

`gh workflow run <workflow> --ref <branch> -f ref=<branch>` — both flags are needed. `--ref` selects which branch the workflow YAML is read from; `-f ref=` sets the `inputs.ref` that the checkout step uses. Without `-f ref=`, the job checks out main regardless of `--ref`.
