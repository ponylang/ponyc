## Fix `\c_api\` functions that don't match the generated header

The C function for a method of a `\c_api\` type could have a different signature from the one in the header that `ponyc` writes. It happened when the program also called the method through a trait, an interface or a union in which the method has a different signature:

```pony
trait val Source
  fun next(x: U8): Any val

primitive \c_api\ Numbers is Source
  fun next(x: U8): U64 => x.u64() + 1

actor Main
  new create(env: Env) =>
    let s: Source = Numbers
    s.next(1)
```

The header declares `Numbers_next` with a `uint64_t` result, but the function could return a pointer to a boxed number instead. C then got an address where it expected the number. A parameter could also have a different type from the one in the header. If C can't use the trait's version of the method, for example because it's partial, the function could be missing, and the program didn't link.

Whether it happened depended on the name of the method and on its parameter and result types. The function now always has the signature of the type's own method.
