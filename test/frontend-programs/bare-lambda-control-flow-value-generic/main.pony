// The bare lambda branches name type parameters of the class and the method
// in their signature. The value's bare lambda type takes those type
// parameters, also when the control-flow expression is inside a lambda.

class C[B: Stringable val]
  fun f[A: Any val](c: Bool, a: Array[A] val, b: B): String =>
    let g =
      if c then
        @{(a: Array[A] val, b: B): String => b.string() + a.size().string()}
      else
        @{(a: Array[A] val, b: B): String => a.size().string() + b.string()}
      end
    let h = {(x: Array[A] val): USize =>
      (if x.size() > 1 then
        @{(a: Array[A] val): USize => a.size() * 10}
      else
        @{(a: Array[A] val): USize => a.size() * 100}
      end)(x) }
    g(a, b) + ":" + h(a).string()

  fun n[A: Any val](c: Bool, a: A): USize =>
    iftype A <: U32 then
      (if c then
        @{(a: A): USize => a.usize()}
      else
        @{(a: A): USize => a.usize() + 1}
      end)(a)
    else
      0
    end

actor Main
  new create(env: Env) =>
    env.out.print(C[U8].f[U16](true, [1; 2], 7))
    env.out.print(C[String].f[Bool](false, [true], "s"))
    env.out.print(C[U8].n[U32](false, 41).string())
    env.out.print(C[U8].n[String](false, "").string())
