// A function can provide a behavior of an interface or a trait. A call in a
// generic body, or in a default body from an interface or a trait, is checked
// against the behavior, and then has to call the function.

interface tag Runs
  be run(out: OutStream, x: String)

interface tag Gives
  be give[A: Stringable val](out: OutStream, x: A)

trait tag Goes
  be go(out: OutStream, x: (U64, U8), y: U8 = 7)

  fun tag go_from_default(out: OutStream) =>
    go(out, (1, 2))
    this .> go(out, (3, 4)) .> go(out where y = 9, x = (5, 6))

actor Function is Goes
  fun tag run(out: OutStream, x: (String | None)) =>
    out.print("function run " + x.string())

  fun tag give[A: Stringable val](out: OutStream, x: A) =>
    out.print("function give " + x.string())

  fun tag go(out: OutStream, x: (Any val | None), y: U8 = 7) =>
    match x
    | (let a: U64, let b: U8) =>
      out.print(
        "function go " + a.string() + " " + b.string() + " " + y.string())
    else
      out.print("wrong argument")
    end

actor Equivalent[A]
  fun tag run(out: OutStream, x: String) =>
    out.print("equivalent run " + x)

class val Class
  new val create() => None

  fun tag run(out: OutStream, x: String) =>
    out.print("class run " + x)

actor Main
  let _env: Env

  new create(env: Env) =>
    _env = env
    let out = env.out
    let function = Function

    call[Function](function, out)
    out.print((chain[Function](function, out) is function).string())
    partially[Function](function, out)
    give[Function](function, out)
    function.go_from_default(out)

    let equivalent: Equivalent[(U8 | None)] = Equivalent[(None | U8)]
    call[Equivalent[(U8 | None)]](equivalent, out)

    call[Class](Class, out)
    let c = Class
    out.print((chain[Class](c, out) is c).string())

    // This one is a behavior, so it runs after this constructor.
    call[Main](this, out)
    out.print("end of create")

  be run(out: OutStream, x: String) =>
    out.print("behavior run " + x)

  fun call[A: Runs #any](a: A, out: OutStream) =>
    a.run(out, "call")

  fun chain[A: Runs #any](a: A, out: OutStream): A =>
    a .> run(out, "one") .> run(out, "two")

  fun partially[A: Runs tag](a: A, out: OutStream) =>
    let f = a~run(out, "partially")
    f()

  fun give[A: Gives #any](a: A, out: OutStream) =>
    a.give[U8](out, 3)
