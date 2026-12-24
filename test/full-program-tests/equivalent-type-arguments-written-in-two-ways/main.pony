// Two and Three are one type, and so are T and (T & Empty), so types that have
// them as type arguments are one type too, however deep they are.
class val A
class val Box[X]

type Two is (A | Box[(A | Box[Two])])
type Three is (A | Box[(A | Box[(A | Box[Three])])])

interface Empty
trait T

class G[X]
primitive Tag[X]

actor Main
  new create(env: Env) =>
    let g: Any ref = G[Three]
    env.out.print(match g | let g': G[Two] ref => "G[Two]" else "else" end)

    let a: Any val = Tag[Two]
    let b: Any val = Tag[Three]
    env.out.print("one primitive: " + (a is b).string())

    let deep: Any ref = G[Array[Array[Array[Array[Array[T]]]]]]
    env.out.print(
      match deep
      | let d: G[Array[Array[Array[Array[Array[(T & Empty)]]]]]] => "deep"
      else
        "else"
      end)
