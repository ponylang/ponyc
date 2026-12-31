## Find implementations of traits and interfaces in pony-doc

Open the page for `Iterator` in the standard library documentation. Under **Known implementors**, follow the link to `ArrayValues` to see how it walks an array.

The list includes documented types that match an interface without naming it in an `is` clause. It can miss a match if the compiler can't infer the type arguments or reaches its work limit. If you write a documentation backend, use `Extractor.compile` to build the index and `program.implementors(entity.tqfn)` to read it.
