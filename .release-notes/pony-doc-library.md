## Choose how pony-doc documents external packages

You can now publish documentation for a library without also publishing a copy of the standard library and each dependency. Run this command from the root of a Corral project with a package named `fruit` after you fetch its dependencies.

```sh
corral run -- pony-doc --corral-dir . fruit
```

The site includes the packages that the compiler loads and your `corral.json` lists. By default, MkDocs and Starlight link to the standard library and to dependencies with published documentation URLs. Info shows external type names as text.

Use `--external include` to generate local pages for imports, `--external omit` to show external types as text, or `--external link` to link to published documentation from a web page. Without either new option, pony-doc continues to include imported packages.

If you implement a custom `Backend`, you now need to declare which modes it supports. For example, a backend that supports only local copies could previously implement just `generate`.

```pony
primitive MyBackend is Backend
  fun generate(program: DocProgram box, output_dir: FilePath, include_private: Bool) ? =>
    MkDocsBackend.generate(program, output_dir, include_private)?
```

Add `capabilities` to the same backend.

```pony
primitive MyBackend is Backend
  fun capabilities(): Array[BackendCapability] val =>
    [ExternalInclude]

  fun generate(program: DocProgram box, output_dir: FilePath, include_private: Bool) ? =>
    MkDocsBackend.generate(program, output_dir, include_private)?
```
