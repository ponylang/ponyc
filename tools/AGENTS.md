# Linting tool source

From the repository root, build the linter with `cmake --build --preset debug`. Run this command to lint `tools/pony-lint/`. To lint another tool, replace the final argument with its directory relative to `build/debug`.

```bash
cd build/debug && PONYPATH=../../tools/lib/ponylang/pony_compiler ./pony-lint ../../tools/pony-lint/
```
