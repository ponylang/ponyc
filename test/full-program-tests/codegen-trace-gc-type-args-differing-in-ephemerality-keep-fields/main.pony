use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// G[String iso] and G[String iso^] are one type at run time, but the type
// checker treats them as unrelated types. So it accepts a match of a
// G[String iso^] ref out of a value held through another member, which a
// G[String iso] tag or T[String iso] tag member can also hold. The same holds
// when an alias hides the ^ (G[SE]), and when an alias names the tag member
// (HT). Main's trace has to keep each String alive. Main garbage collects and
// allocates between reads; if a String were freed, Main would read other data
// in its place. Main declares _early_t, _early_u and _early_h first, so that
// reach finds the ^ types before the others; that order decides which trace
// each holder would get without the fallback for such programs.

trait T[A]

type SE is String iso^

class G[A] is T[A]
  var s: String ref = String

class H[A]
  var s: String ref = String

type HT is H[String iso] tag

primitive Make
  fun apply(text: String): G[String iso^] ref =>
    let g: G[String iso^] ref = G[String iso^]
    g.s = String.>append(text)
    g

actor Main
  var _early_t: (T[String iso^] tag | None) = None
  var _early_u: ((G[String iso^] tag | Any ref) | None) = None
  var _early_h: ((H[String iso^] tag | Any ref) | None) = None
  var _same: (G[String iso] tag | G[String iso^] ref)
  var _any: (G[String iso] tag | Any ref)
  var _super: (T[String iso] tag | Any ref)
  var _alias_arg: (G[String iso] tag | G[SE] ref)
  var _alias_member: (HT | Any ref)

  new create(env: Env) =>
    _same = Make("one")
    _any = Make("two")
    _super = Make("three")
    _alias_arg = Make("four")
    let h: H[String iso^] ref = H[String iso^]
    h.s = String.>append("five")
    _alias_member = h
    next(100)

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())
    let junk = Array[String ref]
    var i: USize = 0
    while i < 1000 do
      junk.push(String.>append("xxxxx"))
      i = i + 1
    end

    var good = false

    match (_same, _any, _super, _alias_arg, _alias_member)
    | (let a: G[String iso^] ref, let b: G[String iso^] ref,
      let c: G[String iso^] ref, let d: G[SE] ref, let e: H[String iso^] ref)
    =>
      good = (a.s == "one") and (b.s == "two") and (c.s == "three") and
        (d.s == "four") and (e.s == "five")
    end

    if not good then
      @pony_exitcode(2)
    elseif n == 0 then
      @pony_exitcode(1)
    else
      next(n - 1)
    end
