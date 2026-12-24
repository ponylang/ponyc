class X
class Y

class G[A]
  let a: A
  new create(a': A) => a = consume a'

trait Finder[A]
  fun z(x: (G[X] ref | G[Y] ref | A)): String =>
    match x
    | let g: (G[X] ref | G[Y] ref) => "g"
    else
      "else"
    end
