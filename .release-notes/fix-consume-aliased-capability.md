## Fix unsound consume capability conversions on aliased references

`ponyc` previously accepted `consume iso`, `consume trn`, `consume ref`, `consume val`, and `consume box` on an aliased `iso!` reference, and `consume trn`, `consume ref`, and `consume val` on an aliased `trn!` reference. Programs could obtain readable, mutable, or immutable aliases while the original `iso` or `trn` reference stayed live and mutable, violating Pony's reference capability guarantees. The same invalid conversions compiled for generic type parameters constrained to `iso` or `trn` and for compound types (unions, tuples, type aliases, intersections, and arrows) containing `iso!` or `trn!`.

`ponyc` now rejects these invalid `consume <cap>` conversions with `can't consume to this capability`. Valid conversions (`consume tag` on `iso!`, `consume box` and `consume tag` on `trn!`), bare `consume`, and capability conversions on non-aliased references continue to compile.
