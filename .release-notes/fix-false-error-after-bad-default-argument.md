## Fix a false second error after a default argument that doesn't type-check

When a method's default argument didn't type-check, ponyc reported that error and then, in some places, a second error that wasn't true:

- a call on a union or intersection receiver also reported "couldn't find" the method;
- a `match` on structural equality also reported "this pattern element doesn't support structural equality";
- an empty array literal passed to the method also reported "an empty array literal must specify the element type or it must be inferable from context";
- a lambda passed to the method also reported "a lambda parameter must specify a type or be inferable from context".

ponyc now reports only the default argument's error.
