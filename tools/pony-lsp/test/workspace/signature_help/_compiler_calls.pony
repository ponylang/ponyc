class _Applied[A: Any val]
  """
  Exercises signature help on calls that the compiler makes or adds to: partial
  applications, object literals, lambdas, and calls that leave out arguments.
  """
  new create(n: U32 = 1) => None

  fun three(a: A, b: U32, c: U32 = 2): U32 => b + c

  fun generic[B: Any val](b: B): B => b

  fun loc(l: SourceLoc = __loc) => None

  fun any(x: Any) => None

  fun string(s: String, n: U32) => None

  fun behave(n: U32) => None

actor _CompilerCalls
  new create(p: _Applied[U8] val) =>
    p~three(3 where c = 4)
    p~three(where c = 5, a = 6)
    p~three()
    p~generic[U16](7)
    p~three(
      8,
      9)
    p.any(p~three(10))
    p.any(p~three())
    _Applied[U8]~create(11)
    this~behave(12)
    p.any(object end)
    p.any(object let f: U32 = 13 end)
    p.any({()(f: U32 = 14) => None})
    p.loc()
    p.string(String, 15)
    with_default()
    _Applied[U8]()
    p.any(_Applied[U8])

  fun with_default(n: U32 = U32(16)) => None

  be behave(n: U32) => None

  fun written_lambda(p: _Applied[U8] val, v: U8) =>
    p.any({(n: U32)(p, v) => p.three(v, n)})

  fun union(u: (_Applied[U8] val | _Other val)) =>
    u~behave(19)
    _Other.any(u~any("a"))

  fun object_apply(o: _Other) =>
    o()

  fun before() => after(where m = 18)

  fun after(n: U32 = 17, m: U32) => None

  fun other(o: _Other) =>
    o.text(where n = 22)
    o.special[U16](23)

class val _Other
  fun text(s: String = "é😀", n: U32 = 1) => None

  fun special[B: Any val](b: B) => None

  fun special[B: Any val](b: B) iftype B <: U8 => None

  fun apply(n: U32 = 21) => None

  fun any(x: Any) => None

  fun behave(n: U32) => None

trait _Defaults
  fun with_default(n: U32 = 24)

  fun after(n: U32 = 25, m: U32)

class _ThroughTrait
  fun apply(d: _Defaults) =>
    d.with_default()
    d.after(where m = 26)
