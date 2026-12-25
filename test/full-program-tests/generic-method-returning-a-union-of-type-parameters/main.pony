// or_else returns the type that it belongs to, with a union of the type's
// parameter and its own as the type argument. Each step of a comparison of two
// of these types makes the union larger, so the comparison never ends. Source
// has to be a trait that the classes provide.

trait Source[A: Any val]
  fun value(): A
  fun or_else[B: Any val](b: B): Source[(A | B)]

class Just[A: Any val] is Source[A]
  let _a: A

  new create(a: A) =>
    _a = a

  fun value(): A => _a

  fun or_else[B: Any val](b: B): Just[(A | B)] =>
    Just[(A | B)](_a)

class Provides[A: Any val] is Source[A]
  let _a: A

  new create(a: A) =>
    _a = a

  fun value(): A => _a

  fun or_else[B: Any val](b: B): Provides[(B | A)] =>
    Provides[(B | A)](_a)

class Converts[A: Any val] is Source[A]
  let _a: A

  new create(a: A) =>
    _a = a

  fun value(): A => _a

  fun or_else[B: Any val](b: B): Source[(A | B)] =>
    Just[(A | B)](_a)

actor Main
  new create(env: Env) =>
    show(env, "just", Just[U8](1))
    show(env, "provides", Provides[U8](2))
    show(env, "converts", Converts[U8](3))

  fun show(env: Env, name: String, source: Source[U8]) =>
    match \exhaustive\ source.or_else[String]("x").value()
    | let n: U8 => env.out.print(name + " " + n.string())
    | let s: String => env.out.print(name + " " + s)
    end
