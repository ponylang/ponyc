## Fix pony-lsp ranges of constructors and of fields with an initializer

If a type has fields with an initializer, pony-lsp got some ranges wrong:

- When you expanded the selection in a constructor, it skipped the constructor and grew to everything from the first field with an initializer to the end of the constructor. Now it grows to the constructor.
- When you expanded the selection in an initializer, it grew from the field to a range like that for each constructor. Now it grows from the field to all the members of the type.
- In the outline and in the search for symbols, a field ended after its type. Now it ends after the initializer.
- A block in an initializer, such as an `if`, could be folded once for each constructor. In a type without a constructor it couldn't be folded at all. Now it has one fold.
