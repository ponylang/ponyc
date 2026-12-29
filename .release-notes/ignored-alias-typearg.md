## Accept generic types and methods passing themselves an ignored alias type argument

`ponyc` now canonicalizes substituted type arguments that a type alias ignores instead of letting them grow on each instantiation of a generic class, interface, or method. Valid programs where an interface, class, or generic method passes itself a type argument through an alias that drops it now compile instead of failing subtyping or reachability depth limits.
