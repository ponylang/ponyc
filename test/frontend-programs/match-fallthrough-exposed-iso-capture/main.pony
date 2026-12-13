// The first case exposes the consumed String as ref through its guard and
// falls through, so the second case can't also bind it as iso.
class Holder
  var alias: (String ref | None) = None
  new ref create() => None
  fun ref steal(s: String ref): Bool =>
    alias = s
    false

actor Main
  new create(env: Env) =>
    let h: Holder ref = Holder
    let s: String iso = recover iso String .> append("hi") end
    match consume s
    | let r: String ref if h.steal(r) => None
    | let i: String iso =>
      let v: String val = consume i
      match h.alias
      | let r2: String ref => r2.append("!")
      end
      env.out.print(v)
    end
