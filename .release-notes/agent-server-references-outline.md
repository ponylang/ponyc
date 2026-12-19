## Add `references` and `outline` queries to pony-agent-server

`pony-agent-server` answered definition questions (what is this type, what can
I call on it) but not relationship questions (what touches this name, what is
the shape of this file). Two queries close that gap.

`references` finds every reference to a type or one of its members, matched by
resolved definition, so same-named members of other types never match:

```json
{"query":"references", "name":"Collector"}
{"query":"references", "type":"Collector", "name":"add"}
```

Each hit reports the file, line, a kind (`call` for methods, `read`/`write` for
fields, `type-use` for types), and the enclosing type and method. A field's
declaration initializer counts as a write. An optional `module` field narrows
the search. This makes dead-field detection (a field with writes but no reads)
and call-site sweeps single queries instead of text searches.

`outline` maps one source file: every declared type with its kind, line, and
docstring presence, and every member with its kind, line, partial marker, and
receiver capability:

```json
{"query":"outline", "file":"src/collector.pony"}
```

Known limitation, documented in the tool README: function chains (`obj~m()`)
lower into synthetic lambda wrappers that the AST visitor skips, so references
through them are not reported; behaviour chains are reported.
