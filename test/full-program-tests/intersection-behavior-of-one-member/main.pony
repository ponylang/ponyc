// `x.f(None)` calls the `f` of B, which takes a (U8 | None). OnlyA implements A
// and not B, and its `f` takes a U8, so it can't run that call. ponyc has to
// compile the program anyway.
trait tag A
  be f(x: U8)

trait tag B
  be f(x: (U8 | None))

actor Both is (A & B)
  let _main: Main
  new create(main: Main) => _main = main
  be f(x: (U8 | None)) =>
    _main.done(if x is None then 1 else 0 end)

actor OnlyA is A
  let _main: Main
  new create(main: Main) => _main = main
  be f(x: U8) => _main.done(x)

actor Main
  let _env: Env
  var _sum: U8 = 0

  new create(env: Env) =>
    _env = env
    go(Both(this))
    later()

  fun go(x: (B & A)) =>
    x.f(None)

  fun later() =>
    let a: A = OnlyA(this)
    a.f(2)

  be done(n: U8) =>
    _sum = _sum + n

    if _sum == 3 then
      _env.exitcode(1)
    end
