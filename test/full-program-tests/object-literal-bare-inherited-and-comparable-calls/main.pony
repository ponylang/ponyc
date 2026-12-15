// A bare call in an object literal's method can name a method the literal
// inherits, or the eq and ne a fieldless literal gets as a primitive. Neither
// is captured from the enclosing scope. A variable named eq still is.
trait T
  fun t_method(): U64 => 7

type TA is T

trait E
  fun eq(that: Any box): Bool => false

primitive Outer
  fun make(): Bool =>
    let p = object val
      fun f(): Bool => eq(this) and not ne(this)
    end
    p.f()

actor Main
  new create(env: Env) =>
    let t_method: U64 = 3
    let inherited = object is TA
      fun f(): U64 => t_method()
    end
    let inherited_eq = object val is E
      fun f(): Bool => eq(this)
    end
    let l = {(): Bool => eq(this)}
    let captured = recover val
      let eq = {(that: Any box): Bool => false} val
      object val
        fun f(): Bool => eq(this)
      end
    end

    let result: String val =
      Outer.make().string() + " " + inherited.f().string() + " " +
        t_method.string() + " " + inherited_eq.f().string() + " " +
        l().string() + " " + captured.f().string()

    if result == "true 7 3 false true false" then
      env.exitcode(1)
    else
      env.err.print(result)
    end
