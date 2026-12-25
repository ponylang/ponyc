## Fix lost objects and wrong method calls with types that differ only in a `^`

The garbage collector could free objects that a program still used. It could happen if the program had two types that differ only in a `^` inside a type argument, such as `Box[String iso]` and `Box[String iso^]`. The program then read memory that had been freed, or crashed.

One case was a tuple in a union. The two types could be anywhere in the program:

```pony
class val Name
  let s: String
  new val create(s': String) => s = s'

class Box[A]

type Entry is (((U8 | None), Name val) | (U8, Name tag))

actor Main
  let _entries: Array[Entry] = []

  new create(env: Env) =>
    Box[String iso]
    Box[String iso^]
    _entries.push((None, Name("pony".clone())))
```

A `match` on `(None, let n: Name val)` can read the `Name`, but the collector could free its string first. Objects in fields and messages could be lost in the same way.

It could also happen without a tuple. If a `match` took an object out of one union, and the program stored it in another union that holds it with a different capability, the program could crash.

The collector could also read the fields of an object that the program holds only as `tag`, while the actor that owns the object changed them.

A method call in a generic class could run the method of another class. This could happen if the program used the generic class with both types, such as `Hold[String iso]` and `Hold[String iso^]`.

The collector now keeps the objects that the program can read, and doesn't read the fields of the ones held only as `tag`. The calls run the right method, with one exception. If a generic class with a type parameter `A` calls a method on a type made from `A!`, such as `T[A!]`, the call can still run the method of another class. To avoid that, use the generic class with only one of the two types.

Some programs that compiled before now give an error. Before, such a program could run the wrong method, read freed memory, or read the fields of an object while another actor changed them.

* "cannot decide whether V is a subtype of T[P], and the program uses both". You get this if a type argument is a recursive type alias that holds an `iso` or `trn` type. You also get it if the type arguments of the two types together hold more than 8 `iso` or `trn` types and differ in more than a `^`. To fix it, put some of those types in a class, and use that class in the type argument. You can also get the error if the comparison of a class and an interface never ends. To fix that, declare that the class provides the interface with `is`.
* "the compiler can't decide how to trace a value of this type for garbage collection". You get this in a generic class that uses both `A` and `A!` in one union, such as `(Box[A] val | Box[A!] tag)`, if the program uses the class with two types that differ only in a `^`. To fix it, use the class with only one of the two types.
