## Fix crashes and wrong values from tuples and numbers in methods called through a trait or interface

Calling a method through a trait or interface could crash or give a wrong value if the method returned a tuple, a number or a `Bool` and the trait or interface declared a wider type, such as `Any val`. A tuple was affected if one of its elements, or a field of an element, had a method that returned the same tuple. A number or a `Bool` was affected in its own methods, as in this program. It segfaulted, and now prints `72057594037927936`:

```pony
interface val HasBswap
  fun bswap(): Any val

actor Main
  new create(env: Env) =>
    let none: HasBswap = Nothing
    none.bswap()
    let n: HasBswap = One()
    match n.bswap()
    | let s: Stringable => env.out.print(s.string())
    end

primitive Nothing
  fun bswap(): Any val => None

primitive One
  fun apply(): HasBswap => U64(1)
```

Whether such a program was affected also depended on the order of its code. Moving a statement could make the problem appear or go away.

The order of the code could also make a function or behavior crash or read wrong values from a tuple parameter, if the trait or interface declared that parameter as a union of tuples. The order no longer changes what the function or behavior reads.
