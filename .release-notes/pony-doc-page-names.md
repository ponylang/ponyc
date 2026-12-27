## Fix `pony-doc` overwriting the pages of a package with a similar name

`pony-doc` wrote two packages to the same pages if their names only differed in a `/` and a `-`, such as `a/b` and `a-b`. The page of one package replaced the page of the other one, and so did the pages of types with the same name. The source pages also got mixed up for names that only differ in a `.` and a `_`.

Each package has its own pages now. The file names of the second package get a number, such as `a-b-2-Same.md`. All other file names stay the same.
