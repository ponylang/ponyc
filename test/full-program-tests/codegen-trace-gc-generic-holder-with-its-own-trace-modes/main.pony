// In a Hold[X iso], a match can take a Box[X iso] val out of `plain` and
// `tuple`, so the trace has to follow its fields. In a Hold[X iso^], the second
// member can hold a Box[X iso] tag that another actor changes, so the trace
// must not. Each Hold has a trace of its own, so the program compiles.
class X

class Box[A: Any #any*]
  let s: String = "read"

class Hold[A: Any #any*]
  let plain: (Box[A] val | Box[A!] tag)
  let tuple: ((U8, Box[A] val) | (U8, Box[A!] tag))
  let kept: (Box[A] val | Box[A!] val)

  new create(b: Box[A] val) =>
    plain = b
    tuple = (U8(1), b)
    kept = b

actor Main
  new create(env: Env) =>
    Hold[X iso^](recover val Box[X iso^] end)
    Hold[X iso](recover val Box[X iso] end)
