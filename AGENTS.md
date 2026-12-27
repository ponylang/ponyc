# ponyc

## Design decisions

Use [the design guide](design/README.md) when making design decisions. You need explicit maintainer permission to add, edit, or remove a document in `design/`. If a principle or an implication is missing, propose it to a maintainer and give the concrete case that prompted it.

## Building

See [Build Steps](BUILD.md#build-steps) for the general procedure and the section for your platform for specific commands. For Nix and NixOS, follow the [Nix contributor build instructions](BUILD.md#contributor-builds).

## Opening PRs

Before opening a PR, verify:

- A debug build succeeds if you change compiled code.
- **Relevant tests pass locally**: Run the tests that cover your change. See [Running tests](DEVELOPING.md#running-tests).
- **pony-lint passes** (if Pony source was changed): Lint any Pony code you touched. For code in `tools/`, see [Linting tool source](tools/AGENTS.md).
- If you change the parser or `pony.g`, follow the [grammar validation instructions](DEVELOPING.md#grammar-changes).
- **Release notes updated** (if the change is user-facing): Load the `pony-release-notes` skill for what needs updating and how.

After opening a PR:

- **Tracking issue for temporarily rejected valid programs**: File a tracking issue (or add to an existing tracking issue for the same area) only when a compiler check rejects programs that are valid under the language design and that the compiler should accept later. For each kind of rejected program, include a complete example, its behavior before and after the change, why the compiler does not accept it yet, and links to the PR and any related GitHub issue. Do not file a tracking issue for programs that compiled only because of a bug or that are invalid under the language design. Document those cases in the PR description and, if user-facing, in the release notes.

## Writing tests

Before adding a compiler or runtime test, follow [Where to put a new test](test/README.md#where-to-put-a-new-test) instead of imitating existing single-case or compile-error directories under `test/`.

## Adding threads or locks

Never add a mutex or a new thread unless the idea came from the human operator or a committer expressly approved it. Pony's runtime is built on a deliberate concurrency model, and adding either is an architectural decision, not an implementation detail. If a change looks like it needs one, stop and raise it rather than writing it.
