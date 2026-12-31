## Fix valid `\noalloc\` methods rejected when the receiver of a call is fixed

In a release build, `ponyc` rejected some valid `\noalloc\` methods with a heap allocation error. In this example, `ponyc` rejected `Example.run`:

```pony
use "jobs"

primitive Forward
  fun \noinline\ apply(b: Box): U64 =>
    // Start is in the jobs package.
    Start((AddOne, b))

primitive Example
  fun \noalloc\ run(): U64 => Forward(Box(10))
```

`Start` is a `\noalloc\` method that takes a tuple. It calls `Job.run` on the first element and passes the second element to it. `AddOne` implements the trait `Job`. `Forward` always passes `AddOne`, and `AddOne` doesn't keep the box, so the box doesn't need the heap.

`ponyc` rejected such a program when a `\noinline\` method, such as `Forward`, passed an object to a `\noalloc\` method, and one of these was also true:

- You compiled without `--thin-lto`, and the object was in a tuple with the receiver, as in the example.
- You compiled with `--thin-lto`, and the `\noalloc\` method also made a call through an interface that a number type of 32 bits or less, such as `U32`, provides.
- You compiled with `--thin-lto`, and the `\noalloc\` method called a method that made another trait or interface call on one of its arguments. The `\noinline\` method always passed the same value for that argument.

`ponyc` also rejected a `\noalloc\` method, with or without `--thin-lto`, when a `match` on a value that is either an object or a number of 32 bits or less, such as `(Tag | U32)`, chose the object whose method received the new object. This didn't need a `\noinline\` method.

`ponyc` now accepts these programs if it inlines every method between the one that chooses the receiver and the trait or interface call that receives the object. It still rejects a program if it doesn't inline one of those methods. For example, it never inlines a method marked `\noinline\`.
