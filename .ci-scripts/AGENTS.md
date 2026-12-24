# .ci-scripts

## Python conventions

- Write for Python 3.9, the version that Xcode's command line tools install. Ruff reports newer syntax. It does not report newer library functions or `X | None` annotations.
- Use only the Python standard library. CI runs each test file directly without installing Python packages.
- Use the Ruff version in the [Python lint workflow](../.github/workflows/lint-python.yml) with its default rules.
- When you add or change a script, add or update its standalone `*_test.py` file. CI finds these files automatically. Run an individual test with `python3 <path>/<name>_test.py`. Each test file must print a one-line summary and exit with 0 on success or 1 on failure.
- Break each new or changed assertion once. Run the test to confirm that the assertion fails, then restore it.

## Local checks

From the repository root, run Ruff and all `.ci-scripts` tests.

```bash
ruff check .ci-scripts
find .ci-scripts -name '*_test.py' -print0 | xargs -0 -n 1 python3
```

## Moving scripts

Import sibling modules by name. When you move a script, move its siblings and importers together so the imports still resolve.

If a module finds the repository root by counting parent directories from `__file__`, update the count when you move it.
