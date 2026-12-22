// The compiler joins adjacent string literals in a `+` chain only when the
// chain is on a String. All other calls run as written.

class Log
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out

  fun ref add(s: String, k: U64 = 0): Log =>
    _out.print("add(" + s + ", " + k.string() + ")")
    this

  fun ref add_partial(s: String): Log ? =>
    _out.print("add_partial(" + s + ")")
    if s == "error" then error end
    this

actor Main
  new create(env: Env) =>
    let log = Log(env.out)

    env.out.print("operators")
    log + "a" + "b"
    env.out.print("explicit call")
    log.add("a") + "b"
    env.out.print("named argument")
    log.add("a" where k = 42) + "b"

    try
      env.out.print("partial first")
      log +? "a" + "b"
      env.out.print("partial second")
      log + "a" +? "b"
      env.out.print("error in the first call")
      log +? "error" + "b"
      env.out.print("not reached")
    else
      env.out.print("error")
    end

    let x = "x"
    env.out.print(x + "a" + "b")
    env.out.print("a" + "b" + x + "c" + "d")
    env.out.print(x + "" + "")
    env.out.print((x + "a\0" + "b").size().string())

    // The receiver of the chain has its own scope.
    env.out.print((let y: String = "y"; y) + "a" + "b")
    env.out.print((match x | let m: String => m end) + "a" + "b")
