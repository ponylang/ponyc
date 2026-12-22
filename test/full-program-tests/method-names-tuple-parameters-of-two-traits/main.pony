// Don't change the number or the nesting of the elements. Without a mark after
// a tuple's element count, both parameter types would have the mangle 22oo22
// followed by 22 o's.
trait val T1
  fun f(p: (String, String, ((String, String), String), String, String, String, String, String, String, String, String, String, String, String, String, String, String, String, String, String, String, String)): String

trait val T2
  fun f(p: ((String, String), (String, String, String, String, String, String, String, String, String, String, String, String, String, String, String, String, String, String, String, String, String, String))): String

class val C is (T1 & T2)
  fun f(p: Any val): String =>
    match p
    | (let a0: String, let a1: String, ((let a2: String, let a3: String), let a4: String), let a5: String, let a6: String, let a7: String, let a8: String, let a9: String, let a10: String, let a11: String, let a12: String, let a13: String, let a14: String, let a15: String, let a16: String, let a17: String, let a18: String, let a19: String, let a20: String, let a21: String, let a22: String, let a23: String) => "A " + a0 + " " + a23
    | ((let b0: String, let b1: String), (let b2: String, let b3: String, let b4: String, let b5: String, let b6: String, let b7: String, let b8: String, let b9: String, let b10: String, let b11: String, let b12: String, let b13: String, let b14: String, let b15: String, let b16: String, let b17: String, let b18: String, let b19: String, let b20: String, let b21: String, let b22: String, let b23: String)) => "B " + b0 + " " + b23
    else "wrong"
    end

actor Main
  new create(env: Env) =>
    let a: T1 = C
    env.out.print(a.f(("a0", "a1", (("a2", "a3"), "a4"), "a5", "a6", "a7", "a8", "a9", "a10", "a11", "a12", "a13", "a14", "a15", "a16", "a17", "a18", "a19", "a20", "a21", "a22", "a23")))
    let b: T2 = C
    env.out.print(b.f((("b0", "b1"), ("b2", "b3", "b4", "b5", "b6", "b7", "b8", "b9", "b10", "b11", "b12", "b13", "b14", "b15", "b16", "b17", "b18", "b19", "b20", "b21", "b22", "b23"))))
