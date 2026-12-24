// Two and Three are one type, written with different numbers of levels. memcpy
// returns its first argument, so one struct has both types here.
use @memcpy[S[Two] ref](dst: S[Three] tag, src: S[Three] tag, n: USize)

class val A
class val Box[T]

type Two is (A | Box[(A | Box[Two])])
type Three is (A | Box[(A | Box[(A | Box[Three])])])

struct S[T]
  var n: U8 = 7

primitive P
  fun same(x: (S[Two] ref, U8), y: ((S[Three] ref, U8) | None)): Bool =>
    x is y

actor Main
  new create(env: Env) =>
    let s: S[Three] ref = S[Three]
    let t: ((S[Three] ref, U8) | None) = (s, 1)
    env.out.print(P.same((@memcpy(s, s, 0), 1), t).string())
    env.out.print(P.same((S[Two], 1), t).string())
