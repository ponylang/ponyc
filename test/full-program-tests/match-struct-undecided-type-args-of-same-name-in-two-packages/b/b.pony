use "../p"

type Two is (A | Box[(A | Box[(A | Box[Two])])])

primitive CallB
  fun apply(): String =>
    f((S[Two], 1))

  fun f(x: ((S[Two] ref, U8) | None)): String =>
    match x
    | (let s: S[Two] ref, let n: U8) => "S"
    else
      "else"
    end
