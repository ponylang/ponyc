## Require inherited method annotations to agree

A type can inherit one method from two traits or interfaces. If the two declared the method with different annotations, such as `\noalloc\` on only one of them, `ponyc` didn't report it. For `\noalloc\`, only the first one after `is` counted, so swapping the two could change whether a program compiled:

```pony
trait A
  fun \noalloc\ f(): U8

trait B
  fun f(): U8 => 1

// Compiled.
primitive C is (A & B)

// Didn't compile.
primitive D is (B & A)
```

`ponyc` now reports an error for both. This applies to `\noalloc\`, `\inline\`, `\noinline\`, `\nomutate\`, `\mutate_only\`, `\mutate_except\` and to annotations of your own. The order in which you list annotations or mutation categories doesn't matter.

To fix the error, give both declarations the same annotations, or declare the method in the type itself:

```pony
primitive C is (A & B)
  fun \noalloc\ f(): U8 => 1
```

You can't put `\noalloc\` on an interface's method. So a type that inherits a `\noalloc\` method from a trait, and the same method from an interface, always has to declare it.

You can also get the error if you list a trait next to a trait that already provides it, and the second one declares the method again with different annotations. Remove the first one from the list.

`\nodoc\` is the exception. It now only applies to the trait or interface method that you write it on, and never causes this error. The generated documentation of a type now includes the methods it inherits from a trait or interface that marks them `\nodoc\`.
