---
name: 32-bit-support-validation
description: Load when validating ponyc 32-bit support. Covers syncing the test machine, building LLVM and ponyc, and running the full test suite on a 32-bit ARM RPi4.
disable-model-invocation: false
---

# Validating 32-bit support

Run the test suite on a 32-bit ARM machine to verify nothing is broken.
The default test machine is `pony-rpi4-32` (user `pi`, checkout at
`/home/pi/code/ponylang/ponyc`). It has a persistent checkout and a built LLVM
that only needs rebuilding when the vendored LLVM changes. For 32-bit x86, use
`create-i386-dev-env`.

This is slow — LLVM builds take many hours, ponyc builds take roughly an hour each,
and the test suites add more on top. Run long steps detached and poll their logs.

## Known ILP32 failures

The 32-bit address space (~3 GB user) constrains what can be compiled and
linked as a single binary. These are current failures, not accepted
limitations — they need to be fixed.

- **The monolithic stdlib test** (`ctest -R stdlib`) compiles every stdlib
  package into one binary. LLVM runs out of memory during code generation
  (the "Function prototypes" phase), regardless of LTO mode, jemalloc, or
  debug/release codegen. Stdlib tests are run per-package instead
  (step 4c / 5c) as a workaround.

## Gotchas (read first)

- **Check the login shell.** If the machine's login shell is not bash (e.g. fish),
  every SSH command must go through bash explicitly — either
  `ssh pi@pony-rpi4-32 bash << 'ENDSSH'` for heredocs or
  `ssh pi@pony-rpi4-32 bash -c '...'` for one-liners.
- **Check the compiler.** The cmake presets default to `clang`/`clang++`. If the
  machine only has GCC, override on every cmake configure:
  `-DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++`.
- **`-mtune=generic` is invalid on ARM GCC.** The `native` preset sets
  `-march=native -mtune=generic`, but GCC on ARM rejects `generic`. Override:
  `"-DCMAKE_C_FLAGS=-march=native" "-DCMAKE_CXX_FLAGS=-march=native"`.
  The LLVM build (`lib/build-libs.cmake`) does not set these flags, so it is not
  affected.
- **Don't run concurrent builds to the same build directory.** If an SSH session
  times out mid-build, kill the orphaned cmake process before starting another —
  two builds writing to the same directory corrupt it.
- **Detach long builds.** Write a bash script to the machine, run it with `nohup`,
  and poll the log file. Don't use `tee` over SSH — it keeps the connection alive
  and the SSH session will time out. Redirect to a file instead.
- **OpenSSL version matters for per-package tests.** The `stdlib-per-package`
  test (steps 4c and 5c) compiles each package with the SSL flag CMake chose
  when it configured the preset, recorded as `PONY_SSL_FLAG` in
  `CMakeCache.txt`. Pass the same flag explicitly if you compile a single
  stdlib package by hand.
- **The per-package test has time limits.** `stdlib-per-package` gives each
  package 3600 seconds to compile and 1800 seconds to run
  (`cmake/RunStdlibTest.cmake`), and the whole test 7200 seconds (its `TIMEOUT`
  property in `CMakeLists.txt`). Nobody has timed it on this machine with
  `--sequential`. `ctest --timeout` doesn't override a test's own `TIMEOUT`, so
  if a limit is hit, raise it in those files for the run and report the times.
- **LLVM build parallelism.** LLVM is memory-hungry. On machines with limited RAM,
  use `-DJOBS=2` (or lower) to avoid OOM during the LLVM build.


## Step 1 — verify the machine is reachable

```bash
ssh -o ConnectTimeout=5 pi@pony-rpi4-32 bash -c '"uname -m && cat /etc/os-release | head -2"'
```

If the machine is not reachable, stop and ask where to run the 32-bit validation.
You need: an SSH-accessible 32-bit ARM Linux machine with a ponyc checkout, GCC,
cmake ≥ 3.25, and Python 3.

## Step 2 — update the repo

```bash
ssh pi@pony-rpi4-32 bash << 'ENDSSH'
cd /home/pi/code/ponylang/ponyc
git fetch origin
git checkout main
git pull origin main
git log --oneline -3
ENDSSH
```

Confirm the log shows the expected HEAD of main.

## Step 3 — ensure LLVM is built and current

Run the libraries build after syncing the checkout. CMake verifies the pinned
archive and prepares fresh sources if the archive or patches changed. An
existing build can reuse its compiled objects. If a rebuild is likely, use the
detached command below.

```bash
ssh pi@pony-rpi4-32 bash << 'ENDSSH'
cd /home/pi/code/ponylang/ponyc
cmake -DJOBS=2 -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ -P lib/build-libs.cmake
ENDSSH
```

### Detached build

Use the same incremental build command in a detached session for a long rebuild.
For an intentional clean build, remove `build/libs` and `build/build_libs` first.
A clean build takes 8+ hours on the RPi.

```bash
ssh pi@pony-rpi4-32 bash << 'ENDSSH'
cat > /home/pi/run-libs-build.sh << 'SCRIPT'
#!/bin/bash
cd /home/pi/code/ponylang/ponyc
cmake -DJOBS=2 -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ -P lib/build-libs.cmake > /home/pi/libs-build.log 2>&1
echo "LIBS_BUILD_EXIT_CODE=$?" >> /home/pi/libs-build.log
SCRIPT
chmod +x /home/pi/run-libs-build.sh
nohup /home/pi/run-libs-build.sh > /dev/null 2>&1 &
echo "libs build started pid $!"
ENDSSH
```

Poll until done:

```bash
ssh pi@pony-rpi4-32 bash -c '"tail -3 /home/pi/libs-build.log"'
```

Wait for `LIBS_BUILD_EXIT_CODE=0`. A nonzero exit code means the build failed —
read the log above the exit code line for the error.

## Test matrix

Run the test matrix on both runtime builds (`debug` and `release`). `PONY_DEBUG=1`
selects debug code generation (`-d`) for suites that read it; leaving it unset
selects release code generation.

- **stdlib per-package** (both codegen modes): runs the `stdlib-per-package` test,
  which compiles and runs each testable package registered in
  `packages/stdlib/_test.pony` individually to stay within the ILP32 address
  space limit.
- **`ci-core` (minus `stdlib`) plus `inherit-programs`**: runs all `ci-core`
  tests except `stdlib` plus `inherit-programs` (labeled `ci-weekly` in
  `CMakeLists.txt`) under `PONY_DEBUG=1`, then re-runs `full-programs`,
  `frontend-programs` and `inherit-programs` in release codegen.
  (`midbehavior-gc` and `noalloc-link` run both codegen modes internally.)
  After configuring a preset (step 4a), list the exact `ci-core` set with:

  ```bash
  ctest --preset debug -N -L ci-core -E "^stdlib$"
  ```

- **tools** (release codegen, once per runtime build): builds the `tool-tests`
  target and runs `ctest -L tools`. After configuring a preset, list the tool
  suites, and the `<name>-binary-is-current` check that runs before each suite,
  with:

  ```bash
  ctest --preset debug -N -L tools
  ```

## Step 4 — build and test with debug runtime

### 4a. Configure

```bash
ssh pi@pony-rpi4-32 bash << 'ENDSSH'
cd /home/pi/code/ponylang/ponyc
rm -rf build/build_debug
cmake --preset debug \
  -DCMAKE_C_COMPILER=gcc \
  -DCMAKE_CXX_COMPILER=g++ \
  "-DCMAKE_C_FLAGS=-march=native" \
  "-DCMAKE_CXX_FLAGS=-march=native"
ENDSSH
```

Verify "Configuring done" and "Build files have been written" in the output.

### 4b. Build ponyc (detached)

```bash
ssh pi@pony-rpi4-32 bash << 'ENDSSH'
cat > /home/pi/run-debug-build.sh << 'SCRIPT'
#!/bin/bash
cd /home/pi/code/ponylang/ponyc
cmake --build --preset debug > /home/pi/debug-build.log 2>&1
echo "DEBUG_BUILD_EXIT_CODE=$?" >> /home/pi/debug-build.log
SCRIPT
chmod +x /home/pi/run-debug-build.sh
nohup /home/pi/run-debug-build.sh > /dev/null 2>&1 &
echo "debug build started pid $!"
ENDSSH
```

Poll:

```bash
ssh pi@pony-rpi4-32 bash -c '"tail -3 /home/pi/debug-build.log"'
```

Wait for `DEBUG_BUILD_EXIT_CODE=0`. Then verify all binaries built:

```bash
ssh pi@pony-rpi4-32 bash << 'ENDSSH'
cd /home/pi/code/ponylang/ponyc/build/debug
for bin in ponyc ponyc-compiler ponylink pony-agent-server pony-dep pony-doc pony-lint pony-lsp pony-mutate; do
  test -x "$bin" && echo "$bin: OK" || echo "$bin: MISSING"
done
ENDSSH
```

All nine must show OK.

### 4c. Run stdlib tests per-package (debug runtime)

Compile and run each testable stdlib package individually in both codegen modes
with the `stdlib-per-package` test. `PONY_STDLIB_TEST_EXCLUDES=--sequential`
runs each package's tests one at a time. Run detached.

```bash
ssh pi@pony-rpi4-32 bash << 'ENDSSH'
cat > /home/pi/run-debug-stdlib-perpkg.sh << 'SCRIPT'
#!/bin/bash
cd /home/pi/code/ponylang/ponyc
LOGFILE=/home/pi/debug-stdlib-perpkg.log

PONY_STDLIB_TEST_EXCLUDES=--sequential PONY_DEBUG=1 \
  ctest --preset debug -R '^stdlib-per-package$' --output-on-failure > "$LOGFILE" 2>&1
rc1=$?
PONY_STDLIB_TEST_EXCLUDES=--sequential \
  ctest --preset debug -R '^stdlib-per-package$' --output-on-failure >> "$LOGFILE" 2>&1
rc2=$?

if [ $rc1 -eq 0 ] && [ $rc2 -eq 0 ]; then
  echo "DEBUG_STDLIB_PERPKG_EXIT_CODE=0" >> "$LOGFILE"
else
  echo "DEBUG_STDLIB_PERPKG_EXIT_CODE=1 (debug_codegen=$rc1 release_codegen=$rc2)" >> "$LOGFILE"
fi
SCRIPT
chmod +x /home/pi/run-debug-stdlib-perpkg.sh
nohup /home/pi/run-debug-stdlib-perpkg.sh > /dev/null 2>&1 &
echo "debug per-package stdlib tests started pid $!"
ENDSSH
```

Poll:

```bash
ssh pi@pony-rpi4-32 bash -c '"tail -5 /home/pi/debug-stdlib-perpkg.log"'
```

Wait for `DEBUG_STDLIB_PERPKG_EXIT_CODE=0`.

### 4d. Run ci-core tests (minus stdlib) plus inherit-programs (debug runtime)

Run the `ci-core` tests (excluding the monolithic `stdlib` test) and
`inherit-programs` under debug codegen, then re-run `full-programs`,
`frontend-programs` and `inherit-programs` under release codegen.

```bash
ssh pi@pony-rpi4-32 bash << 'ENDSSH'
cat > /home/pi/run-debug-ci-core.sh << 'SCRIPT'
#!/bin/bash
cd /home/pi/code/ponylang/ponyc
echo "=== debug codegen (ci-core minus stdlib) ===" > /home/pi/debug-ci-core.log
PONY_FULL_PROGRAM_PARALLEL=1 PONY_DEBUG=1 ctest --preset debug -L ci-core -E "^stdlib$" >> /home/pi/debug-ci-core.log 2>&1
rc1=$?
echo "=== debug codegen (inherit-programs) ===" >> /home/pi/debug-ci-core.log
PONY_FULL_PROGRAM_PARALLEL=1 PONY_DEBUG=1 ctest --preset debug -R "^inherit-programs$" >> /home/pi/debug-ci-core.log 2>&1
rc2=$?
echo "=== release codegen (full-programs, frontend-programs and inherit-programs) ===" >> /home/pi/debug-ci-core.log
PONY_FULL_PROGRAM_PARALLEL=1 ctest --preset debug -R "^(full-programs|frontend-programs|inherit-programs)$" >> /home/pi/debug-ci-core.log 2>&1
rc3=$?

if [ $rc1 -eq 0 ] && [ $rc2 -eq 0 ] && [ $rc3 -eq 0 ]; then
  echo "DEBUG_CI_CORE_EXIT_CODE=0" >> /home/pi/debug-ci-core.log
else
  echo "DEBUG_CI_CORE_EXIT_CODE=1 (ci_core_debug=$rc1 inherit_debug=$rc2 release_codegen=$rc3)" >> /home/pi/debug-ci-core.log
fi
SCRIPT
chmod +x /home/pi/run-debug-ci-core.sh
nohup /home/pi/run-debug-ci-core.sh > /dev/null 2>&1 &
echo "ci-core tests started pid $!"
ENDSSH
```

Poll:

```bash
ssh pi@pony-rpi4-32 bash -c '"tail -5 /home/pi/debug-ci-core.log"'
```

Wait for `DEBUG_CI_CORE_EXIT_CODE=0`.

### 4e. Build tool test binaries (after ponyc build completes)

```bash
ssh pi@pony-rpi4-32 bash << 'ENDSSH'
cat > /home/pi/run-debug-tool-build.sh << 'SCRIPT'
#!/bin/bash
cd /home/pi/code/ponylang/ponyc
cmake --build --preset debug --target tool-tests > /home/pi/debug-tool-build.log 2>&1
echo "TOOL_BUILD_EXIT_CODE=$?" >> /home/pi/debug-tool-build.log
SCRIPT
chmod +x /home/pi/run-debug-tool-build.sh
nohup /home/pi/run-debug-tool-build.sh > /dev/null 2>&1 &
echo "tool build started pid $!"
ENDSSH
```

Poll and wait for `TOOL_BUILD_EXIT_CODE=0`.

### 4f. Run tool tests (debug runtime)

```bash
ssh pi@pony-rpi4-32 bash << 'ENDSSH'
cat > /home/pi/run-debug-tools.sh << 'SCRIPT'
#!/bin/bash
cd /home/pi/code/ponylang/ponyc
ctest --preset debug -L tools > /home/pi/debug-tools.log 2>&1
rc=$?
echo "DEBUG_TOOLS_EXIT_CODE=$rc" >> /home/pi/debug-tools.log
SCRIPT
chmod +x /home/pi/run-debug-tools.sh
nohup /home/pi/run-debug-tools.sh > /dev/null 2>&1 &
echo "tool tests started pid $!"
ENDSSH
```

Poll:

```bash
ssh pi@pony-rpi4-32 bash -c '"tail -5 /home/pi/debug-tools.log"'
```

Wait for `DEBUG_TOOLS_EXIT_CODE=0`.

## Step 5 — build and test with release runtime

Repeat the full test matrix with a release-built runtime and compiler.

### 5a. Configure

```bash
ssh pi@pony-rpi4-32 bash << 'ENDSSH'
cd /home/pi/code/ponylang/ponyc
rm -rf build/build_release
cmake --preset release \
  -DCMAKE_C_COMPILER=gcc \
  -DCMAKE_CXX_COMPILER=g++ \
  "-DCMAKE_C_FLAGS=-march=native" \
  "-DCMAKE_CXX_FLAGS=-march=native"
ENDSSH
```

### 5b. Build ponyc (detached)

Same as step 4b but using the release preset.

```bash
ssh pi@pony-rpi4-32 bash << 'ENDSSH'
cat > /home/pi/run-release-build.sh << 'SCRIPT'
#!/bin/bash
cd /home/pi/code/ponylang/ponyc
cmake --build --preset release > /home/pi/release-build.log 2>&1
echo "RELEASE_BUILD_EXIT_CODE=$?" >> /home/pi/release-build.log
SCRIPT
chmod +x /home/pi/run-release-build.sh
nohup /home/pi/run-release-build.sh > /dev/null 2>&1 &
echo "release build started pid $!"
ENDSSH
```

Poll and wait for `RELEASE_BUILD_EXIT_CODE=0`. Verify binaries as in 4b
(using `build/release` instead of `build/debug`).

### 5c. Run stdlib tests per-package (release runtime)

Same as step 4c but using the release preset.

```bash
ssh pi@pony-rpi4-32 bash << 'ENDSSH'
cat > /home/pi/run-release-stdlib-perpkg.sh << 'SCRIPT'
#!/bin/bash
cd /home/pi/code/ponylang/ponyc
LOGFILE=/home/pi/release-stdlib-perpkg.log

PONY_STDLIB_TEST_EXCLUDES=--sequential PONY_DEBUG=1 \
  ctest --preset release -R '^stdlib-per-package$' --output-on-failure > "$LOGFILE" 2>&1
rc1=$?
PONY_STDLIB_TEST_EXCLUDES=--sequential \
  ctest --preset release -R '^stdlib-per-package$' --output-on-failure >> "$LOGFILE" 2>&1
rc2=$?

if [ $rc1 -eq 0 ] && [ $rc2 -eq 0 ]; then
  echo "RELEASE_STDLIB_PERPKG_EXIT_CODE=0" >> "$LOGFILE"
else
  echo "RELEASE_STDLIB_PERPKG_EXIT_CODE=1 (debug_codegen=$rc1 release_codegen=$rc2)" >> "$LOGFILE"
fi
SCRIPT
chmod +x /home/pi/run-release-stdlib-perpkg.sh
nohup /home/pi/run-release-stdlib-perpkg.sh > /dev/null 2>&1 &
echo "release per-package stdlib tests started pid $!"
ENDSSH
```

Poll and wait for `RELEASE_STDLIB_PERPKG_EXIT_CODE=0`.

### 5d. Run ci-core tests (minus stdlib) plus inherit-programs (release runtime)

Same as step 4d but using the release preset.

```bash
ssh pi@pony-rpi4-32 bash << 'ENDSSH'
cat > /home/pi/run-release-ci-core.sh << 'SCRIPT'
#!/bin/bash
cd /home/pi/code/ponylang/ponyc
echo "=== debug codegen (ci-core minus stdlib) ===" > /home/pi/release-ci-core.log
PONY_FULL_PROGRAM_PARALLEL=1 PONY_DEBUG=1 ctest --preset release -L ci-core -E "^stdlib$" >> /home/pi/release-ci-core.log 2>&1
rc1=$?
echo "=== debug codegen (inherit-programs) ===" >> /home/pi/release-ci-core.log
PONY_FULL_PROGRAM_PARALLEL=1 PONY_DEBUG=1 ctest --preset release -R "^inherit-programs$" >> /home/pi/release-ci-core.log 2>&1
rc2=$?
echo "=== release codegen (full-programs, frontend-programs and inherit-programs) ===" >> /home/pi/release-ci-core.log
PONY_FULL_PROGRAM_PARALLEL=1 ctest --preset release -R "^(full-programs|frontend-programs|inherit-programs)$" >> /home/pi/release-ci-core.log 2>&1
rc3=$?

if [ $rc1 -eq 0 ] && [ $rc2 -eq 0 ] && [ $rc3 -eq 0 ]; then
  echo "RELEASE_CI_CORE_EXIT_CODE=0" >> /home/pi/release-ci-core.log
else
  echo "RELEASE_CI_CORE_EXIT_CODE=1 (ci_core_debug=$rc1 inherit_debug=$rc2 release_codegen=$rc3)" >> /home/pi/release-ci-core.log
fi
SCRIPT
chmod +x /home/pi/run-release-ci-core.sh
nohup /home/pi/run-release-ci-core.sh > /dev/null 2>&1 &
echo "ci-core tests started pid $!"
ENDSSH
```

Poll and wait for `RELEASE_CI_CORE_EXIT_CODE=0`.

### 5e. Build and run tool tests (release runtime)

Same as steps 4e/4f but using the release preset.

```bash
ssh pi@pony-rpi4-32 bash << 'ENDSSH'
cat > /home/pi/run-release-tool-build.sh << 'SCRIPT'
#!/bin/bash
cd /home/pi/code/ponylang/ponyc
cmake --build --preset release --target tool-tests > /home/pi/release-tool-build.log 2>&1
echo "TOOL_BUILD_EXIT_CODE=$?" >> /home/pi/release-tool-build.log
SCRIPT
chmod +x /home/pi/run-release-tool-build.sh
nohup /home/pi/run-release-tool-build.sh > /dev/null 2>&1 &
echo "tool build started pid $!"
ENDSSH
```

Poll and wait for `TOOL_BUILD_EXIT_CODE=0`.

```bash
ssh pi@pony-rpi4-32 bash << 'ENDSSH'
cat > /home/pi/run-release-tools.sh << 'SCRIPT'
#!/bin/bash
cd /home/pi/code/ponylang/ponyc
ctest --preset release -L tools > /home/pi/release-tools.log 2>&1
rc=$?
echo "RELEASE_TOOLS_EXIT_CODE=$rc" >> /home/pi/release-tools.log
SCRIPT
chmod +x /home/pi/run-release-tools.sh
nohup /home/pi/run-release-tools.sh > /dev/null 2>&1 &
echo "tool tests started pid $!"
ENDSSH
```

Poll and wait for `RELEASE_TOOLS_EXIT_CODE=0`.

## Step 6 — report results

Summarize which steps passed and which failed. Report each result individually:

- LLVM version and whether it needed rebuilding
- Debug runtime build: pass/fail (all nine binaries from step 4b built)
- Debug runtime — ci-core (minus stdlib) plus inherit-programs (debug codegen): pass/fail
- Debug runtime — full-programs, frontend-programs and inherit-programs (release codegen): pass/fail
- Debug runtime — stdlib per-package (debug codegen): pass/fail per package
- Debug runtime — stdlib per-package (release codegen): pass/fail per package
- Debug runtime — tool tests: pass/fail
- Release runtime build: pass/fail (all nine binaries from step 4b built)
- Release runtime — ci-core (minus stdlib) plus inherit-programs (debug codegen): pass/fail
- Release runtime — full-programs, frontend-programs and inherit-programs (release codegen): pass/fail
- Release runtime — stdlib per-package (debug codegen): pass/fail per package
- Release runtime — stdlib per-package (release codegen): pass/fail per package
- Release runtime — tool tests: pass/fail

## Cleanup

Kill any orphaned build processes and remove log files when done:

```bash
ssh pi@pony-rpi4-32 bash << 'ENDSSH'
pkill -f "cmake --build" 2>/dev/null
pkill -f "ctest --preset" 2>/dev/null
pkill -f "run-.*\.sh" 2>/dev/null
rm -f /home/pi/run-*.sh /home/pi/*-build.log /home/pi/*-tool-build.log /home/pi/*-ci-core.log /home/pi/*-tools.log /home/pi/*-stdlib-perpkg.log
ENDSSH
```

Do not remove the `build/` directory — it holds the built LLVM and ponyc, which
persist for the next validation run.
