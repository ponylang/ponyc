## Fix valid calls rejected on a union with an `iso` or a `trn` member

`ponyc` can treat an `iso` or a `trn` receiver as a `ref` for a call, if the arguments are safe to move into it and the result is safe to move out of it. For a union, it only checked the result of the whole call, which has the results of all the members. So the result of one member could make the call an error for another one. In this example, `Counter` only returns a `U8`, but the call was an error because `Names` can return a `Name ref`:

```pony
class Name
class Counter
  fun ref next(): U8 => 1
class Names
  fun ref next(): (U8 | Name ref) => Name

primitive P
  fun f(x: (Counter iso | Names ref)): (U8 | Name ref) => x.next()
```

It compiles now. A call can run the method of an `iso` or a `trn` member if that method's own result is safe to move out of the member, whatever the other members return. The arguments still have to be safe to move into it.
