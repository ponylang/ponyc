## Fix segfaults and failed matches with traits and interfaces for some type and method names

A call to a method through a trait or interface could segfault. In a `match`, a case for a trait or interface could fail to match a value whose type implements that trait or interface. The program compiled without an error.

Whether this happened depended on the names of the types and methods in the program. A program with one trait and six small classes could segfault, and then work after you renamed a class. Adding a type somewhere else in the program could also cause the problem or hide it.

ponyc no longer misses a type or a method because of its name.
