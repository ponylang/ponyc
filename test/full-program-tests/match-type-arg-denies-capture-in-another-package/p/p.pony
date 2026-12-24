class D
class Inner[A]
  fun show(x: (A | None | D ref)): String =>
    match x
    | let d: D ref => "D"
    else
      "else"
    end
