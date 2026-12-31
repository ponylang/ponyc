---
name: upgrade-llvm
description: Load when upgrading the vendored LLVM release archive in ponyc. Covers the per-version commit strategy, the shared CMake and Nix archive pin, downstream patches, and common API migration patterns.
disable-model-invocation: false
---

# Upgrading the vendored LLVM in ponyc

CMake and Nix use the llvm-project archive in `lib/llvm/source.json`.
Pony's patches live in `lib/llvm/patches/`. Run the commands from the ponyc
repo root unless a command names a separate LLVM checkout.

## Strategy

Upgrade one major version at a time, and give each version its own commit. One
PR can carry more than one version. Separate commits show which LLVM version
each source change came from, and let you bisect the branch when something
breaks. ponylang repos squash-merge, so those commits become one commit on
`main` — you can only bisect them while the branch is open.

## Steps

Steps 1, 8, and 9 run once for the PR. Steps 2 through 7 repeat for each major
version you move through.

### 1. Branch

Branch off `main`.

### 2. Select the upstream release

Use the full `llvm-project-XX.Y.Z.src.tar.xz` asset from the LLVM release.
The build consumes LLVM, Clang, LLD, and compiler-rt from the same tree.
Get the asset URL and published SHA-256, and resolve the release tag to its
commit (the `^{}` entry for an annotated tag):

```bash
version=XX.Y.Z
gh release view "llvmorg-${version}" -R llvm/llvm-project --json assets \
  --jq ".assets[] | select(.name == \"llvm-project-${version}.src.tar.xz\") | {url, digest}"
git ls-remote https://github.com/llvm/llvm-project "refs/tags/llvmorg-${version}" "refs/tags/llvmorg-${version}^{}"
```

### 3. Update the shared pin

Set `url`, `sha256` (64 hexadecimal digits), and `revision` in
`lib/llvm/source.json`. Both builds verify the downloaded archive bytes.
The Nix libraries package also exposes the upstream commit as `llvmRevision`.

### 4. Check the patches and license texts

Configure the libraries against the new archive. Use the appropriate Windows
libraries preset on Windows.

```bash
cmake --preset libs -S lib
```

CMake extracts fresh source when the archive or patches change and applies
the diffs in filename order. If a patch fails, inspect the affected code at
the new release in a separate LLVM checkout. Remove a patch if upstream now
implements its fix. Otherwise rebase it and replace the diff. Rerun configure
to verify the complete patch set against the pinned archive.

To develop a patch, apply the preceding diffs to your checkout and stage that
baseline. Edit the affected files, test with the local checkout override in
[BUILD.md](../../../BUILD.md#working-on-llvm), and save the unstaged diff for
the patch. Preserve the explanation at the top of an existing patch.

Compare the notices in `licenses/` with the new LLVM source. Update each
notice that changed. Keep the copyright lines for each project.

| File in `licenses/` | Source in llvm-project |
| --- | --- |
| `llvm.txt`, `clang.txt`, `lld.txt`, `compiler-rt.txt` | `LICENSE.TXT` in each project directory |
| `regex.txt` | Notices in `llvm/lib/Support/regcomp.c`, `regex_impl.h` and `regstrlcpy.c` |
| `xxhash.txt` | Notice in `llvm/lib/Support/xxhash.cpp` |
| `unicode.txt` | Both notices in `llvm/lib/Support/ConvertUTF.cpp` and `llvm/lib/Support/UnicodeNameToCodepointGenerated.cpp` |
| `msvc-setup.txt` | MIT license in `llvm/include/llvm/WindowsDriver/MSVCSetupApi.h` |

### 5. Commit the upgrade

Commit `lib/llvm/source.json`, any patch and notice changes, and the
corresponding ponyc changes for this version together.

### 6. Build, and fix what breaks

```bash
cmake -DJOBS=<n> -P lib/build-libs.cmake
cmake --preset release
cmake --build --preset release
```

Use the default LLVM source for this check so the build exercises the archive
and the committed patches. See BUILD.md for platform presets and parallelism.
Fix compile errors from LLVM API changes and amend the upgrade commit.
A change to an intrinsic can still compile and fail later when ponyc emits
a Pony program. Run the tests in step 7.

### 7. Run the tests

```bash
ctest --preset release -L ci-core
```

The `ci-core` label covers the `libponyc.tests-*` tests, where the codegen
assertions live, along with the full-program, stdlib, and examples tests.

A failure that only shows up in one config, or on one platform, will not appear
here, and most configs and platforms are not in PR CI. Before merge, dispatch
Tier 2, Tier 3, and Release-Mode Checks on the upgrade branch:

```bash
gh workflow run ponyc-tier2.yml -R ponylang/ponyc --ref <branch> -f ref=<branch>
gh workflow run ponyc-tier3.yml -R ponylang/ponyc --ref <branch> -f ref=<branch>
gh workflow run ponyc-release-mode-checks.yml -R ponylang/ponyc --ref <branch> -f ref=<branch>
```

For what Tier 2 covers, see
[ponyc CI Tiers](https://www.ponylang.io/contribute/ci/ponyc-ci-tiers/).

The Nix package has a separate [build and installed-tool check](../../../BUILD.md#nix-and-nixos).
To run it on the upgrade branch in CI, dispatch the `Nix package` workflow with
the branch as its `ref` input.

To reproduce a tier-3 BSD or i386 failure, the `create-dragonfly-dev-env`,
`create-freebsd-dev-env`, `create-openbsd-dev-env`, and `create-i386-dev-env`
skills stand up a local VM matching that CI job.

### 8. Add a release note

An LLVM upgrade is user-facing. Add `.release-notes/update-llvm-to-XX.md`:

```markdown
## Update to LLVM XX.Y.Z

We've updated the LLVM version used to build Pony from AA.B.C to XX.Y.Z.
```

Do not edit `next-release.md`; CI aggregates the individual files.

### 9. Push and open the PR

Title the PR `Update to LLVM XX.Y.Z`, matching the release note. Before merging,
a Pony team member adds a `changelog - changed` label, which puts a line built
from the PR title into that CHANGELOG section. That is a separate mechanism from
the release note file, which reaches `next-release.md` on its own.

## Common migration patterns

### `LLVMConst*` to `LLVMBuild*` (constant expression removal)

LLVM removed a number of constant expression functions. The `LLVMBuild*`
equivalents constant-fold when given constant operands, so they compute the
same thing; they take a builder and a name as well:

```c
// Before:
return LLVMConstShl(l_value, r_value);
// After:
return LLVMBuildShl(c->builder, l_value, r_value, "");
```

`LLVMConstICmp`, `LLVMConstFCmp`, `LLVMConstShl`, and `LLVMConstMul` are gone
from LLVM 22.1.6's `Core.h`. `LLVMConstAdd` and `LLVMConstSub` are still there
and carry no deprecation, but ponyc calls none of the six.

### Deprecated to newer API variants

On the clang and gcc builds ponyc's C files compile with `-Werror`, so a
deprecated LLVM C function fails the build if its declaration carries
`LLVM_ATTRIBUTE_C_DEPRECATED`, which produces a compiler warning. The MSVC build
passes `/wd4996` alongside `/WX`, so the same call compiles clean on Windows.

A function marked deprecated only in a doc comment produces no warning
anywhere. The headers use two spellings for that, `@deprecated` and a plain
`Deprecated: use X instead`, so grep for both when you want to know what ponyc
calls that upstream has marked. The list below is a starting point, not a
complete one.

`LLVMGetMDKindID` carried the attribute rather than a doc comment, so it did
fail the build. That migration is done; `src/` now calls
`LLVMGetMDKindIDInContext`. `LLVMBuildNUWNeg` also carries the attribute — its
replacement is `LLVMBuildNeg` followed by `LLVMSetNUW`, which ponyc wraps as
`LLVMSetNoUnsignedWrap` in `host.cc`. `LLVMBuildNSWNeg` is not deprecated.

### A new link-time dependency

An LLVM upgrade can make ponyc need a system library it did not need before,
and the need can be Windows-only, so a local Linux build will not show it. The
LLVM 21 upgrade (`22e84c4a1`) added `ntdll.lib` to the Windows link line in
`src/libponyc/platform/vcvars.c` and to three `CMakeLists.txt` files.

### Intrinsic signature changes

LLVM can change an intrinsic's signature in a major version. These do not show
up as compile errors; ponyc builds clean. They surface as a module verification
failure when ponyc compiles a Pony program (`Incorrect number of arguments
passed to called function!`), which is why step 7 runs the tests.

- **LLVM 22**: `llvm.lifetime.start` and `llvm.lifetime.end` dropped their
  leading `i64 size` argument and now take a single pointer. ponyc emits these
  in `gencall_lifetime_start` and `gencall_lifetime_end` (`gencall.c`). Drop
  the size operand, drop the `type` parameter the size was computed from, and
  call with one argument:

```c
// Before (2 args: size, ptr):
LLVMValueRef args[2];
args[0] = LLVMConstInt(c->i64, size, false);
args[1] = ptr;
LLVMBuildCall2(c->builder, func_type, func, args, 2, "");
// After (1 arg: ptr):
LLVMBuildCall2(c->builder, func_type, func, &ptr, 1, "");
```

`CodegenTest.LifetimeIntrinsicsHaveSinglePointerArgument` in
`test/libponyc/codegen.cc` asserts the emitted argument count. When a later
LLVM changes another intrinsic's signature, assert its argument count the same
way.

### C++ API changes

ponyc also embeds LLD (`genexe.cc`) and clang's frontend (`gencshim.cc`). Those
C++ APIs carry no stability guarantee and break more often than LLVM's C API.

- **LLVM 19**: `DIBuilder::insertDeclare` returns `DbgInstPtr` (PointerUnion)
  instead of `Instruction*`. If callers don't use the return value, change the
  wrapper's return type to `void`.
- **LLVM 20**: `Intrinsic::getDeclaration` to
  `Intrinsic::getOrInsertDeclaration`.
- **LLVM 20**: Optimizer extension point callbacks
  (`registerOptimizerEarlyEPCallback`, `registerOptimizerLastEPCallback`) now
  take a `ThinOrFullLTOPhase` parameter in the lambda.
- **LLVM 21**: `Attribute::NoCapture` to
  `Attribute::getWithCaptureInfo(ctx, CaptureInfo::none())`.
- **LLVM 21**: `LintPass()` requires a `bool AbortOnError` parameter:
  `LintPass(false)`.
- **LLVM 22**: `createTargetMachine` takes a `const Triple&` instead of a
  `StringRef`; wrap with `Triple(opt->triple)`. ponyc made this change under
  LLVM 21, in `3eae0a119`, while the `StringRef` overload was still there and
  deprecated.

## APIs to check on every upgrade

APIs ponyc calls that a future LLVM may break:

| API | Location | Likely replacement |
|-----|----------|-------------------|
| `LLVMArrayType` | codegen.c, gendesc.c, genident.c, genreference.c | `LLVMArrayType2` (`uint64_t` count) |
| `LLVMConstArray` | gendesc.c, genident.c, genreference.c | `LLVMConstArray2` (`uint64_t` count) |
| `LLVMConstStringInContext` | codegen.c | `LLVMConstStringInContext2` (`size_t` length) |
| `LLVMConstNeg` | genoperator.c | `LLVMBuildNeg` |
| `LLVMConstNot` | genmutate.c, genoperator.c | `LLVMBuildNot` |
| `LLVMConstXor` | genoperator.c | `LLVMBuildXor` |
| `LLVMConstTrunc` | genreference.c | `LLVMBuildTrunc` |

The first three carry an `@deprecated` doc comment; the other four are not
deprecated. The build fails once one of them gains the deprecation attribute or
is removed. Re-check this table against the new headers as part of the upgrade.

## Files typically modified

- `lib/llvm/source.json` — release archive URL, SHA-256 and upstream commit
- `lib/llvm/patches/` — patch files, added or removed
- `.release-notes/` — the release note
- `src/libponyc/codegen/genoperator.c` — constant expression replacements
- `src/libponyc/codegen/genreference.c` — constant expression replacements
- `src/libponyc/codegen/gendebug.cc`, `gendebug.h` — debug info API changes
- `src/libponyc/codegen/host.cc` — target machine, intrinsics
- `src/libponyc/codegen/genopt.cc` — optimizer pass pipeline
- `src/libponyc/codegen/gendesc.c` — array and descriptor construction
- `src/libponyc/codegen/genident.c` — array construction
- `src/libponyc/codegen/codegen.c` — core codegen types and helpers
- `src/libponyc/codegen/gencontrol.c` — metadata APIs
- `src/libponyc/codegen/gencall.c`, `gencall.h` — intrinsic emission
  (lifetime markers, memcpy and memmove)
- `src/libponyc/codegen/genexe.cc` — embedded LLD
- `src/libponyc/codegen/gencshim.cc` — embedded clang frontend
- `src/libponyc/platform/vcvars.c`, `src/ponyc-compiler/CMakeLists.txt`,
  `test/libponyc/CMakeLists.txt`, `benchmarks/micro/libponyc/CMakeLists.txt` — link
  dependencies
- `test/libponyc/codegen.cc` — codegen assertions

A bigger LLVM can also push a CI job past its disk limit. During the LLVM 22
upgrade we moved the OpenBSD tier-3 job onto a dedicated 50 GB data disk; the
script that creates it is in `.ci-scripts/bsd/`.
