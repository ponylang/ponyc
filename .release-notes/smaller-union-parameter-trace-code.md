## Reduce generated code size for sends to union-typed behaviour parameters

When a behaviour parameter's type is a union that mixes `val`, `tag` or mutable members, such as `(Foo iso | Bar val)`, or that has a tuple member, the compiler emitted that parameter's garbage collector code at every send to the behaviour. Programs with many such sends grew large. A program with 200 sends to a union of 32 classes had a 528 KB code section, and a program with 200 sends to a union of 16 tuple types had an 853 KB code section.

The compiler now generates that code once for each such type, and each send calls it. The same two programs now have 285 KB and 299 KB code sections, and they compile in 2.5 s and 2.6 s instead of 4.3 s and 9.0 s.
