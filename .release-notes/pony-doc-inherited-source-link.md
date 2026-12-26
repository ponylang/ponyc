## Fix broken source links for inherited methods in `pony-doc`

If a type inherits a method from a trait or an interface in another package, the "[Source]" link of the method in the documentation from `pony-doc` went to a page that doesn't exist. For `class Apple is Equatable[Apple]` in a package `fruit`, the link for `ne` was `src/fruit/compare.md`. It's now `src/builtin/compare.md`.

`pony-doc` makes no page for a source file in which nothing is documented, such as one that only has private types. A method that comes from there now has no link.
