class val Foo

trait val T1
  fun f(p: (String, U8)): String

trait val T2
  fun f(p: (Foo, U8)): String

class val C is (T1 & T2)
  fun f(p: Any val): String =>
    match p
    | (let s: String, _) => "string " + s
    | (let x: Foo, _) => "foo"
    else
      "?"
    end

actor Main
  new create(env: Env) =>
    let a: T1 = C
    env.out.print(a.f(("a", 1)))
    let b: T2 = C
    env.out.print(b.f((Foo, 2)))
