## Fix wrong memory access with a union that repeats a number type

A program could read or write the wrong memory if it used an array of numbers as an array of a union in which every member is that number type. This printed a number that looks like part of an address, instead of `5`:

```pony
actor Main
  new create(env: Env) =>
    let a = Array[U64]
    let b: Array[(U64 | U64)] = a
    b.push(5)
    try env.out.print(a(0)?.string()) end
```

The same happened if the union used an alias for the type, as in `(U64 | Word)` with `type Word is U64`, or the type with another capability, as in `(U64 | U64 box)`. It also happened with other generic classes, such as a `Box[(U64 | U64)]` used as a `Box[U64]`. Some of these programs crashed.

`ponyc` also rejected some bare lambdas with a union like that in their type. They compile now.

A `match` on the result of a bare method, called on an intersection in generic code, could also skip a case that fits the value. Whether it did depended on the argument of the call.
