## Fix `pony-dep clean` removing dependencies that only a subpackage uses

`pony-dep clean` only looked for `use "ext:..."` in the package that is directly in the source directory. If a package below it was the only one to use a dependency, `clean` removed that dependency. The same was true for a dependency that only a subpackage of another dependency uses.

`clean` now looks in every package in the source directory, and in every package of a dependency that it keeps. If it can't read one of them, it removes nothing. It also stops with an error if the source directory is inside of the `ext` directory, because it could remove the source then.
