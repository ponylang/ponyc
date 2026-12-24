## Fix wrong matches and freed memory with types that differ only in a `^`

If a program used a generic type with `iso` and with `iso^` in its type arguments, such as `K[String iso]` and `K[String iso^]`, `ponyc` could lose track of which traits, interfaces and unions those types belong to. What went wrong depended on which one it saw first.

A `match` could skip an object that it should accept. This printed `none`, and prints `K` now:

```pony
class X

trait T[A]
  fun name(): String

class K[A] is T[A]
  fun name(): String => "K"

actor Main
  var k: K[X iso^] = K[X iso^]
  var other: (T[X iso] | None) = None

  new create(env: Env) =>
    let u: (T[X iso^] | None) = k
    match u
    | let t: T[X iso^] => env.out.print(t.name())
    | None => env.out.print("none")
    end
```

The garbage collector could also free what an object references while the program still used it. That happened if a field held the object as a trait in a union, such as `(T1 tag | T2[String iso^] box)`.

Not every case is fixed. The garbage collector can still free what an object in a tuple references. And if a field can hold a `K[String iso] tag` and a `K[String iso^] box`, it can't tell the two apart. It can free what the second one references, or crash because another actor changes the first one at the same time. A `match` can't tell them apart either, and accepts a `K[String iso^]` where the pattern is a `K[String iso]`, or a trait or interface of that type, such as `T[String iso]`. A `match` in a method that the program uses with both types can still go wrong too.
