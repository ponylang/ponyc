## Fix misleading errors for an `iftype` subject that isn't a type parameter

The subject of an `iftype` condition or method guard must be a type parameter or a tuple of type parameters. When it wasn't, ponyc's error depended on how the subject was written:

- In a method body or guard, a subject that named a type from another package, such as the builtin `U8`, or some types from the same package, such as one declared later in the same file, got "can't find definition of ...". So did a misspelled type parameter.
- A guard whose subject named a value or a type got the message for an `iftype` condition.
- A tuple subject that named the same type parameter twice, such as `iftype (A, A) <: (Bar, Bar)`, got "can't reuse name 'A'", pointing at the type parameter's declaration.
- In an `or` guard, where each branch must name the same single type parameter, a tuple subject got "must be a type parameter or a tuple of type parameters", and a builtin type or a value in a later branch got "all branches of an 'or' guard must constrain the same type parameter".

Now ponyc reports each of these at the subject: "the subtype in an iftype condition must be a type parameter or a tuple of type parameters", or the same with "guard" for a method guard. A repeated type parameter gets "the subtype in an iftype condition names the type parameter 'A' more than once", or the same with "guard" for a method guard. Any subject in an `or` guard that isn't a single type parameter gets "the subtype in each branch of an iftype 'or' guard must be a single type parameter".
