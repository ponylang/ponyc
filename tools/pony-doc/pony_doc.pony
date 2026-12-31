"""
pony-doc: The documentation generator for Pony source files.

Generates documentation from a compiled Pony program using a pluggable
backend. The tool is distributed alongside ponyc and shares its version
number.

**Pipeline:**

1. **Argument parsing** — parse CLI options for output directory, backend
   selection, privacy settings, and target module path.
2. **Module path setup** — locate the ponyc standard library relative to the
   executable location, then append PONYPATH entries.
3. **Compilation** — compile the target module through the traits pass via
   pony_compiler, producing an AST with trait methods resolved.
4. **Extraction** — walk the compiled program AST and build a documentation IR
   (`DocProgram`) containing modules, entities, methods, fields, type
   parameters, and source locations.
5. **Generation** — pass the IR to the selected backend.

**Library documentation:**

Use `--corral-dir DIR` to read `DIR/corral.json`. Run pony-doc with the
same module search paths as your build. For example, after you fetch
dependencies, run `corral run -- pony-doc --corral-dir . fruit`. Only
packages in the manifest that the compiler loads count as local.
Without a manifest option, the target directory and its subdirectories
count as local. The usual exclusions for imported modules named `test`
or `builtin_test` still apply. Use relative paths with forward slashes
in `packages`. Each directory name can contain ASCII letters, digits,
dots, hyphens and underscores.

* `--external include` generates local pages for imports. This is the
  default without `--corral-dir`.
* `--external link` links to the standard library and, with `--corral-dir`,
  to published dependencies.
  This is the default for MkDocs and Starlight with `--corral-dir`. Info
  does not support this mode.
* `--external omit` shows external type names as text. This is the default
  for Info with `--corral-dir`.

For link and omit, use a fresh MkDocs output directory. MkDocs publishes
all files under `docs/`, including pages from previous runs.

The web backends use the project's optional `info.documentation_url` as
the site URL. In link mode with `--corral-dir`, pony-doc reads the same
field in each `_corral/*/corral.json`. Use an HTTP or HTTPS URL with a
DNS name or IPv4 address and no credentials, query or fragment.
Percent-encode path characters other than ASCII letters, digits and
`/-_.~:`. For example, write `+` as `%2B`.
If the URL is missing or the published page name is ambiguous,
pony-doc shows the type name as text. External links use page names made
of ASCII letters, digits, hyphens and underscores.

For simple inline Markdown links in docstrings, use the filenames from
a run without `--external` or `--corral-dir`. For example, write
`[UnitTest.set_up](pony_test-UnitTest.md#set_up)`. Both web backends
adjust these links when filtering changes the page names.

When a type has no page, its name appears as text in signatures. For a
missing API page in a docstring, pony-doc keeps the label as text. For
example, if the program does not import `term`, readers see `term` where
the docstring says `[term](term--index.md)`.

Use `--strict-links` to stop before writing output if a docstring refers
to a missing API page. The error names the module or declaration and
the link destination. The check covers simple inline Markdown links to
`module--index.md` for any module and `module-Type.md` for modules that
the compiler loaded.
The check does not fetch URLs or verify heading IDs.

**Known implementors:**

Trait and interface pages link to the documented types that implement
them. This includes subtraits, subinterfaces and types that match an
interface without an `is` clause. The list can miss a match if the
compiler cannot infer the type arguments or reaches its work limit.

For a custom backend, call `Extractor.compile` and pass a trait or
interface's `tqfn` to `DocProgram.implementors`. The compiler needs
exclusive access to the program while it checks each pair of types.
`Extractor.apply` accepts a shared program and leaves the index empty.

Deeply nested types and expressions can exhaust a scheduler thread's
stack. Give the compiler the same stack size that ponyc requests.
Declare `use @use_compiler_stack_size[None]()` at the top of your file.
Add this function to your `Main` actor, as in pony-doc's `main.pony`.

```pony
  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    @use_compiler_stack_size()
```

**Backends:**

*MkDocs* (`--backend mkdocs`, default) — writes a directory tree ready for
`mkdocs build` or `mkdocs serve` with the Material theme:

```
<program>-docs/
  mkdocs.yml
  docs/
    index.md                  (module listing)
    <tqfn>.md                 (one per type)
    <tqfn>--index.md          (one per module)
    src/<module>/<file>.md    (source code)
    assets/
      logo.png
```

*Starlight* (`--backend starlight`) writes an Astro project in
`<program>-starlight/`. Run `npm install` there with Node.js 22.23.4 or
later. Use `npm run dev` for a local preview or `npm run build` to write
the site to `dist/`. Only the site build and preview need Node.js.

Astro resolves links to pages in the site at build time.
When you regenerate the project, `pony-doc`
overwrites its configuration and current pages. It leaves old files on disk.
Publish only `dist/`. Source pages show entire files, including private
declarations.

*Info* (`--backend info`) — writes a single GNU Info file readable by any
Info viewer (Emacs, standalone `info`, `pinfo`):

```
<program>.info
```
"""
