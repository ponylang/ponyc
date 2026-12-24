use "../p"

interface Grow[A]
  fun f(): Grow[W[A]]

type Two is Grow[U8]

primitive CallA
  fun apply(): String =>
    f((S[Two], 1))

  fun f(x: ((S[Two] ref, U8) | None)): String =>
    match x
    | (let s: S[Two] ref, let n: U8) => "S"
    else
      "else"
    end
