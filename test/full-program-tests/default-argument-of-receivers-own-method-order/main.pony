// A call through a trait evaluates the arguments that it has, then the
// receiver, and then the omitted default arguments in the order of the
// parameters, as a call on a class does. `= __loc` is the caller's location, so
// the call passes it, whichever other arguments it omits.
use @printf[I32](fmt: Pointer[U8] tag, ...)

primitive _Say
  fun apply(x: String): String =>
    @printf("%s ".cstring(), x.cstring())
    x

trait _T
  fun f(a: String = _Say("trait a"), b: String = _Say("trait b"),
    loc: SourceLoc = __loc, c: String = _Say("trait c")): USize
  fun update(i: String, o: String = _Say("trait o"), value: String): String

class _C is _T
  new create() => None
  fun f(a: String = _Say("a"), b: String = _Say("b"),
    loc: SourceLoc = __loc, c: String = _Say("c")): USize
  =>
    @printf("| %s %s %s\n".cstring(), a.cstring(), b.cstring(), c.cstring())
    loc.line()
  fun update(i: String, o: String = _Say("o"), value: String): String =>
    @printf("| %s %s %s\n".cstring(), i.cstring(), o.cstring(),
      value.cstring())
    "updated"

actor Main
  new create(env: Env) =>
    let line = __loc.line()
    let lines = [
      _through_trait().f()
      _through_trait().f(where c = _Say("given c"), a = _Say("given a"))
      _through_trait().f(_Say("given a"))
      _direct().f()
      _direct().f(where c = _Say("given c"), a = _Say("given a"))
    ]
    for l in lines.values() do @printf("%zu ".cstring(), l - line) end
    @printf("\n".cstring())

    let t = _through_trait()
    let chained = t
      .> f(where c = _Say("given c"), a = _Say("given a"))
      .> f()
    let same = if chained is t then "same" else "other" end
    @printf("%s\n".cstring(), same.cstring())
    let updated = (_through_trait()(_Say("index")) = _Say("value"))
    @printf("%s\n".cstring(), updated.cstring())

  fun tag _through_trait(): _T => _Say("receiver"); _C
  fun tag _direct(): _C => _Say("receiver"); _C
