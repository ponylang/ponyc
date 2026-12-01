# ponyc

<!-- contributor-only -->
## Contributing with an AI assistant

Load the `pony-skills` skill when you start work on this project. Use the Pony skills it identifies for your task.

Read [CONTRIBUTING.md](CONTRIBUTING.md).
<!-- /contributor-only -->

## Design decisions

Use [the design guide](design/README.md) when making design decisions. You need explicit maintainer permission to add, edit, or remove a document in `design/`. If a principle or an implication is missing, propose it to a maintainer and give the concrete case that prompted it.

## Building

See [Build Steps](BUILD.md#build-steps) for the general procedure and the section for your platform for specific commands. For Nix and NixOS, follow the [Nix contributor build instructions](BUILD.md#contributor-builds).

## Opening PRs

Before opening a PR, verify:

- A debug build succeeds if you change compiled code.
- **Relevant tests pass locally**: Run the tests that cover your change. See [Running tests](CONTRIBUTING.md#running-tests). [Run an extra CI tier manually](CONTRIBUTING.md#run-ci-manually-on-a-branch) only for a specific risk that tier covers.
- **pony-lint passes** (if Pony source was changed): Lint any Pony code you touched. For code in `tools/`, see [Linting tool source](tools/AGENTS.md).
- If you change the parser or `pony.g`, follow the [grammar validation instructions](CONTRIBUTING.md#grammar-changes).
- **Release notes updated** (if the change is user-facing): Load the `pony-release-notes` skill for what needs updating and how.

## Adding threads or locks

Never add a mutex or a new thread unless the idea came from the human operator or a committer expressly approved it. Pony's runtime is built on a deliberate concurrency model, and adding either is an architectural decision, not an implementation detail. If a change looks like it needs one, stop and raise it rather than writing it.
