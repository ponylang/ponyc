# Contributing

It's good to hear that you want to contribute to Pony!

There are a number of ways to contribute to Pony. As this document is a little long, feel free to jump to the section that applies to you currently:

* [AI-assisted contributions](#ai-assisted-contributions)
* [Feature request](#feature-request)
* [Bug report](#bug-report)
* [How to contribute](#how-to-contribute)
* [Running tests](#running-tests)
* [Pull request](#pull-request)

Additional notes regarding formatting:

* [Documentation formatting](#documentation-formatting)
* [Code formatting](#code-formatting)
* [Standard Library File Naming](#standard-library-file-naming)

## AI-assisted contributions

We appreciate contributions, whatever the source. If AI tools help you contribute to Pony, we're glad to have you. Many of us use them too.

That also means we know what AI-assisted code looks like when no one's reviewed it, and we won't merge PRs that read that way. If your contribution is clearly AI-assisted, you have an extra responsibility before opening it.

The Pony project publishes a set of LLM skills at [ponylang/llm-skills](https://github.com/ponylang/llm-skills). Familiarize yourself with what's there and make sure your contribution uses the ones that apply to it. A PR that adds an API might lean on `pony-software-design` as you build it, `pony-test-design` for its tests, and `pony-release-notes` for the user-facing change. Which ones apply depends on your PR.

One skill isn't optional: `pony-code-review`. We recommend running it against any contribution. For clearly AI-assisted PRs, we require it. Run it. Understand every finding. Then address it — by fixing it, or by dismissing it with a justification you can defend in the PR. The review surfaces the kind of issues a human maintainer would catch, but it isn't infallible. What you can't do is skip a finding because you didn't understand it. Don't open the PR until you've worked through them all.

If the review surfaces something you don't understand or don't know how to answer, stop. Don't open the PR. Come to the [Pony Zulip](https://ponylang.zulipchat.com/) and ask. We are happy to teach. We enjoy helping people learn Pony.

What we won't do is teach an AI. If a PR's open questions can only be resolved by maintainers explaining things to you so you can relay them to your AI for the next round, that's not a code review. That's us teaching a tool that won't remember any of it. Our time is better spent on the contributor who came to Zulip first.

You don't have to disclose AI use, though saying so up front often makes review faster. What you do have to do is stand behind the code. If you can't answer questions about why your PR looks the way it does, it isn't ready.

### Junk PRs

This isn't new policy. Long before AI tools were any good, low-effort PRs that wasted maintainer time could get a contributor blocked. That hasn't changed. What's changed is how easy it has become to produce a junk PR. One won't get you blocked. A pattern of them will. How many makes a pattern is our call.

We don't owe anyone our time. We choose to give it. Don't waste it.

## Feature request

For any feature requests or enhancements to the Pony distribution, it is quite likely that you have to go through our [RFC process](https://github.com/ponylang/rfcs). Before opening or submitting any feature requests, please make sure you are familiar with the RFC process and follow the process as required.

If you submit a pull request to implement a new feature without going through the RFC process, it may be closed with a polite request to submit an RFC first.

## Bug report

First of all please [search existing issues](https://github.com/ponylang/ponyc/issues) to make sure your issue hasn't already been reported. If you cannot find a suitable issue — [create a new one](https://github.com/ponylang/ponyc/issues/new).

Provide the following details:

* short summary of what you was trying to achieve,
* a code causing the bug,
* expected result,
* actual results and
* environment details: at least operating system and compiler version (`ponyc -v`).

If possible, try to isolate the problem and provide just enough code to demonstrate it. Add any related information which might help to fix the issue.

## How to contribute

We use a fairly standard GitHub pull request workflow. If you have already contributed to a project via GitHub pull request, you can skip this section and proceed to the [specific details of what we ask for in a pull request](#pull-request). If this is your first time contributing to a project via GitHub, read on.

Here is the basic GitHub workflow:

1. Fork the ponyc repo. you can do this via the GitHub website. This will result in you having your own copy of the ponyc repo under your GitHub account.
2. Clone your ponyc repo to your local machine
3. Make a branch for your change
4. Make your change on that branch
5. Push your change to your repo
6. Use the github ui to open a PR

Some things to note that aren't immediately obvious to folks just starting out:

1. Your fork doesn't automatically stay up to date with change in the main repo.
2. Any changes you make on your branch that you used for the PR will automatically appear in the PR so if you have more than 1 PR, be sure to always create different branches for them.
3. Weird things happen with commit history if you don't create your PR branches off of main so always make sure you have the main branch checked out before creating a branch for a PR

If you feel overwhelmed at any point, don't worry, it can be a lot to learn when you get started. Feel free to reach out via [Zulip](https://ponylang.zulipchat.com/#narrow/stream/192795-contribute-to-Pony).

You can get help using GitHub via [the official documentation](https://help.github.com/). Some highlights include:

* [Fork A Repo](https://help.github.com/articles/fork-a-repo/)
* [Creating a pull request](https://help.github.com/articles/creating-a-pull-request/)
* [Syncing a fork](https://help.github.com/articles/syncing-a-fork/)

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

To run the tool tests, first build their test binaries.

```bash
cmake --build --preset debug --target tool-tests
ctest --preset debug -L tools
```

### Test environment variables

Use these variables to change how ponyc compiles Pony code during a test or tool build. Set a variable to `1` to enable it. Unset it to use the default for that test or build.

* `PONY_DEBUG=1` enables debug code generation (`-d`).
* `PONY_THIN_LTO=1` enables thin link-time optimization (`--thin-lto`).
* `PONY_CHECKTREE=1` adds `--checktree` when compiling the `full-programs` tests. The `inherit-programs` tests always use `--checktree`.

Both `PONY_DEBUG` and `PONY_THIN_LTO` apply when CTest compiles the `stdlib`, `stdlib-per-package`, `full-programs`, `inherit-programs`, and `examples` suites or the `mutation-reports` fixture. The `midbehavior-gc` test also uses `PONY_THIN_LTO`. It compiles its test program with both debug and release code generation. The `noalloc-link` test ignores both variables. It compiles its test programs with release code generation and both full and thin link-time optimization, and it also compiles the accepted program with debug code generation.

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

### Run CI manually on a branch

Use the automatic pull request checks for routine CI. Run Release-Mode Checks, Tier 2, or Tier 3 manually only when you have a specific reason to think your change could cause a failure in that tier. The automatic pull request checks build and test ponyc on x86-64 Linux with glibc. They also build the runtime, but not the compiler, with GCC for 32-bit x86. Tier 2 tests Windows, macOS, Alpine Linux, Debian 13, and arm64 Linux. For example, use Tier 2 if you suspect a failure on one of those platforms and can't test it locally.

Only project contributors with write access to `ponylang/ponyc` can start CI workflows manually in that repository. Sign in to the GitHub CLI (`gh`) with an account that has write access. To run the Tier 2 tests, replace both occurrences of `my-branch` with the name of a branch in `ponylang/ponyc`.

```bash
gh workflow run ponyc-tier2.yml -R ponylang/ponyc --ref my-branch -f ref=my-branch
```

`--ref` selects the branch containing the workflow definition. The Tier 2 workflow also takes a `ref` input that defaults to `main`. Pass `-f ref=my-branch` so it checks out your branch for testing.

## Pull request

While we don't require that your pull request be a single commit, note that we will end up squashing all your commits into a single commit when we merge. While your PR is in review, we may ask for additional changes, please do not squash those commits while the review is underway. We ask that you not squash while a review is underway as it can make it hard to follow what is going on.

When opening your pull request, please make sure that the initial comment on the PR is the commit message we should use when we merge. Making sure your commit message conforms to these guidelines for [writ(ing) a good commit message](http://chris.beams.io/posts/git-commit/).

Make sure to issue 1 pull request per feature. Don't lump unrelated changes together. If you find yourself using the word "and" in your commit comment, you
are probably doing too much for a single PR.

We keep a [CHANGELOG](CHANGELOG.md) of all software changes with behavioural effects in ponyc. If your PR includes such changes (rather than say a documentation update), a Pony team member will do the following before merging it, so that the PR will be automatically added to the CHANGELOG:

* Ensure that the ticket is tagged with one or more appropriate "changelog - *" labels - each label corresponds to a section of the changelog where this change will be automatically mentioned.
* Ensure that the ticket title is appropriate - the title will be used as the summary of the change, so it should be appropriately formatted, including a ticket reference if the PR is a fix to an existing bug ticket.
  * For example, an appropriate title for a PR that fixes a bug reported in issue ticket #98 might look like:
  * *Fixed compiler crash related to tuple recovery (issue #98)*

Once those conditions are met, the PR can be merged, and an automated system will immediately add the entry to the changelog. Keeping the changelog entries out of the file changes in the PR helps to avoid conflicts and other administrative headaches when many PRs are in progress.

Any change that involves a changelog entry will trigger a bot to request that you add release notes to your PR.

Pull requests from accounts that aren't members of the Ponylang organization require approval from a member before running. Approval is required after each update that you make. This could involve a lot of waiting on your part for approvals. If you are opening PRs to verify that changes all pass CI before "opening it for real", we strongly suggest that you open the PR against the `main` branch of your fork. CI will then run in your fork and you don't need to wait for approval from a Ponylang member.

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

## Documentation Formatting

When contributing to documentation, try to keep the following style guidelines in mind:

* Wherever possible, try to match the style of surrounding documentation.
* Avoid hard-wrapping lines within paragraphs (using line breaks in the middle of or between sentences to make lines shorter than a certain length). Instead, turn on soft-wrapping in your editor and expect the documentation renderer to let the text flow to the width of the container.
* Apply code highlighting to identifier names, such as types, fields, variables and parameters via the customary markdown syntax of wrapping the name in backticks.

## Code Formatting

For code formatting guidelines please see [The Style Guide](https://github.com/ponylang/ponyc/blob/main/STYLE_GUIDE.md).

## Standard Library File Naming

For standard library file naming guidelines see [The Style Guide](https://github.com/ponylang/ponyc/blob/main/STYLE_GUIDE.md#naming).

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
* Run ponyc or the test suite from `build/debug-coverage` with environment variable: `LLVM_PROFILE_FILE="build/debug-coverage/coverage.profraw"`
* generate coverage data:

  ```bash
  llvm-profdata merge -sparse -output=build/debug-coverage/coverage.profdata build/debug-coverage/coverage.profraw
  ```

* show coverage data (only for `lexer.c` in this case):

  ```bash
  llvm-cov show ./build/debug-coverage/libponyc.tests -instr-profile=./build/debug-coverage/coverage.profdata src/libponyc/ast/lexer.c
  ```
