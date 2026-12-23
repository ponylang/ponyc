## Fix pony-lsp ranges of methods that reach into other methods

The range of a method in pony-lsp could end far below the method. If you folded it, other methods disappeared too. The outline of your editor could show the wrong method, and expanding the selection could jump to another method. This happened, for example, if a variable got its type from a method further down in the file, or if the method had an empty string in it.

Some code could not be folded, or not completely. If a method ended with a docstring, the fold stopped at the first line of the docstring. If the last type in a file had a lambda, an object literal or a lambda type in it, the fold of that type stopped there, and the methods after it had no fold. All of these now fold completely.

If you use the `pony_compiler` library, `AST.end_pos` and `AST.span` now return the right end for string literals. It was wrong for empty strings, for triple-quoted strings and for strings with more than one line, and it was missing for a string at the end of a file.
