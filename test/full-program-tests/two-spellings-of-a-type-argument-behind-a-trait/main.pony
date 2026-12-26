// Two types that differ only in the `^` of a type argument are different types,
// and a trait can be a supertype of just one of them. Each must have the
// methods that a call through its supertypes uses, whichever type the compiler
// reaches first. In each part with a call, the type that it reaches first is
// not the one that the call needs, so don't reorder the calls in `create`.
class val Wrap[A: #any*]

// The class has both types: `Page[String iso^]` is first.
trait Text[A: #any*]
  fun text(): String

class Page[A: #any*] is Text[A]
  let _text: String = "class"
  fun text(): String => _text

// The trait has both types: `Text2[String iso^]` is first, behind an alias.
type Moved is String iso^

trait Text2[A: #any*]
  fun text(): String

class Page2[A] is Text2[A]
  let _text: String = "trait"
  fun text(): String => _text

// The union has both types: `(Text3[String iso^] | Blank)` is first.
trait Text3[A: #any*]
  fun text(): String

class Page3[A] is Text3[A]
  let _text: String = "union"
  fun text(): String => _text

class Blank
  let _count: U64 = 3
  fun text(): String => "blank"

// A generic class has both types: `Reader[String iso^]` is first. The program
// has `Text4[String iso]` only as the type of the parameter `text`.
trait Text4[A: #any*]
  fun text(): String

class Page4[A] is Text4[A]
  let _text: String = "parameter"
  fun text(): String => _text

class Reader[A: Any #any*]
  fun read(text: Text4[A]): String => text.text()

// The class isn't generic, and its trait has the `^`: `Text5[String iso]` is
// first.
trait Text5[A: #any*]
  fun text(): String

class Page5 is Text5[String iso^]
  let _text: String = "provided"
  fun text(): String => _text

// `Right[String iso]` is first, and the interface is `HasWrap[String iso^]`.
interface val HasWrap[A: #any*]
  fun wrap(): (Wrap[A] | None)
  fun name(): String

class val Wrong[A: #any*]
  fun wrap(): (Wrap[A] | None) => None
  fun name(): String => "wrong"

class val Right[A: #any*]
  fun wrap(): (Wrap[A] | None) => None
  fun name(): String => "right"
  fun hop(): String => "hop"

// A boxed tuple is inside another one, and `(Wrap[String iso^], U8)` is first.
type Inner is ((Wrap[String iso], U8) | (String, String))

trait val Nested
  fun result(): ((Any val, Any val), (U8 | U16))
  fun param(p: ((Inner, U8) | (Inner, U16))): String

class val NestedC is Nested
  fun result(): ((Inner, U8) | (Inner, U16)) =>
    let x: Inner = (Wrap[String iso], 1)
    (x, U8(7))

  fun param(p: ((Any val, Any val), (U8 | U16))): String =>
    Second(p._1)

primitive Second
  fun apply(p: (Any val, Any val)): String =>
    match p._2
    | let s: String => s
    | let n: U8 => n.string()
    else
      "wrong"
    end

primitive Pair[A]
  fun apply(): (Wrap[A^], U8) => (Wrap[A^], 9)

// Checking `Cycle[P1, P2, P3, String iso]` against `Pairs[P1, P2]` takes more
// steps than the compiler allows, so it goes through `Steps[String iso]`.
// `Steps[String iso^]` is first.
primitive P1
primitive P2
primitive P3

interface Steps[A: #any*]
  fun step(): Steps[A]
  fun count(): U32
  fun wrap(): (Wrap[A] | None)

interface Pairs[A, B]
  fun step(): Pairs[B, A]
  fun count(): U32

class Cycle[A, B, C, D]
  let _count: U32
  new create(count': U32) => _count = count'
  fun step(): Cycle[B, C, A, D] => Cycle[B, C, A, D](_count + 1)
  fun count(): U32 => _count
  fun wrap(): (Wrap[D] | None) => None

actor Main
  let _steps: (Steps[String iso^] | None) = None
  let _page: (Page[String iso^] | None) = None
  let _text2: (Text2[Moved] | None) = None
  let _text3: (Text3[String iso^] | Blank) = Blank
  let _reader: (Reader[String iso^] | None) = None
  let _text5: (Text5[String iso] | None) = None

  new create(env: Env) =>
    env.out.print(_text3.text())
    env.out.print(Pair[String iso]()._2.string())
    first(Right[String iso])
    let w: HasWrap[String iso^] = Wrong[String iso^]
    texts(env)
    union(env, Page3[String iso])
    env.out.print(second())
    nested(env)
    let steps: Steps[String iso] = Cycle[P1, P2, P3, String iso](7)
    let pairs: Pairs[P1, P2] = steps
    env.out.print(pairs.count().string())

  fun texts(env: Env) =>
    let t: Text[String iso] = Page[String iso]
    env.out.print(t.text())
    let t2: Text2[String iso] = Page2[String iso]
    env.out.print(t2.text())
    env.out.print(Reader[String iso].read(Page4[String iso]))
    let t5: Text5[String iso^] = Page5
    env.out.print(t5.text())

  fun union(env: Env, t: (Text3[String iso] | Blank)) =>
    env.out.print(t.text())

  fun first(x: Right[String iso]): String => x.hop()

  fun second(): String =>
    let r: HasWrap[String iso^] = Right[String iso^]
    r.name()

  fun nested(env: Env) =>
    let n: Nested = NestedC
    env.out.print(Second(n.result()._1))
    let x: Inner = (Wrap[String iso], 2)
    env.out.print(n.param((x, U8(7))))
