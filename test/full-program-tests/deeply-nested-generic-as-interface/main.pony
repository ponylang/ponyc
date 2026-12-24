// The type arguments nest seven deep, and each level of Cell is an Out through
// its own methods. Reach has to find each of those pairs for the calls to run,
// and for the match, which starts from Any.
interface val Out[X: Any val]
  fun out(): X

class val Cell[X: Any val] is Stringable
  let _x: X
  new val create(x: X) => _x = x
  fun out(): X => _x
  fun string(): String iso^ => "cell".clone()

type Cells is Cell[Cell[Cell[Cell[Cell[Cell[Cell[U8]]]]]]]
type Outs is Out[Out[Out[Out[Out[Out[Out[U8]]]]]]]

actor Main
  new create(env: Env) =>
    let cells: Cells =
      Cell[Cell[Cell[Cell[Cell[Cell[Cell[U8]]]]]]](
        Cell[Cell[Cell[Cell[Cell[Cell[U8]]]]]](
          Cell[Cell[Cell[Cell[Cell[U8]]]]](
            Cell[Cell[Cell[Cell[U8]]]](
              Cell[Cell[Cell[U8]]](Cell[Cell[U8]](Cell[U8](7)))))))
    let outs: Outs = cells
    let any: Any val = cells

    let called = outs.out().out().out().out().out().out().out()
    let matched =
      match any
      | let o: Outs => o.out().out().out().out().out().out().out()
      else 0
      end
    let other =
      match any
      | let o: Out[Out[Out[Out[Out[Out[Out[U16]]]]]]] => true
      else false
      end

    if (called == 7) and (matched == 7) and not other then
      env.exitcode(1)
    else
      env.err.print(called.string() + " " + matched.string() + " " +
        other.string())
    end
