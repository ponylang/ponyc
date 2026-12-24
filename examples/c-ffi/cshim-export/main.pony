use geo = "geometry"
use @report[I64](tally: Tally ref, square: geo.Square)

class \c_api\ Tally
  """
  A running total. C calls `add` on it.
  """
  var _total: I64 = 0

  fun ref add(n: I64) => _total = _total + n
  fun total(): I64 => _total

actor Main
  new create(env: Env) =>
    let tally: Tally ref = Tally
    let area = @report(tally, geo.Square(5))
    env.out.print("area from C: " + area.string())
    env.out.print("total after C: " + tally.total().string())
