// The error leaves the assignment to `a` while `a` is consumed, and the
// caller catches it. If this compiled, `a` and `h.k` would be two `iso`
// references to one object.
class Holder
  var k: (String iso | None) = None
  fun ref take(s: String iso) => k = consume s
class C
  var a: String iso = recover iso String .> append("hello") end
  fun ref f(h: Holder, c: Bool) ? =>
    a = (h.take(consume a); if c then error end; recover iso String end)
actor Main
  new create(env: Env) =>
    let c: C ref = C
    let h: Holder ref = Holder
    try c.f(h, true)? end
    env.out.print("two iso refs to one object: " + (c.a is h.k).string())
