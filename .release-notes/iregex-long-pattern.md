## Fix a crash and very long times when compiling an I-Regexp pattern

`IRegexpCompiler.parse` and `IRegexpCompiler.compile` crashed your program for a very long pattern, such as one with 200,000 letters, or with 200,000 nested parentheses. A pattern in a JSONPath filter could do that too. You now get the "Pattern too complex" error, as you do for shorter patterns that are over the limit. If a pattern has a lot of parentheses but isn't complex otherwise, it compiles.

Some patterns took very long. One of 6 KB that has `\p{Lu}` 1,000 times in one pair of brackets kept your program busy for minutes. It now takes a fraction of a second.

The limit now also counts nested `?`, `*` and `+`, as in `((a?)?)?`, and nested alternatives, as in `(a|(b|(c|d)))`. A pattern with many thousands of those compiled before, and is now too complex.
