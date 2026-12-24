// Each literal is in a branch where `A` is a `Stringable val`. An `A` in its
// text is still `A`, so the literal fits a type that is written with `A`. As an
// `A`, a U8 is passed as a number, and as a `Stringable val` it's passed as an
// object.
interface val Holder[X: Any val]
  fun get(): X

primitive Id
  fun apply[X: Any val](x: X): X => x

class val Name is Stringable
  let _name: String
  new val create(name: String) => _name = name
  fun string(): String iso^ => _name.clone()

primitive Literals[A: Any val]
  fun run(a: A, b: A, out: OutStream) =>
    iftype A <: Stringable val then
      let results = Array[String]

      let bare: @{(A, A): A} = @{(x: A, y: A): A => y}
      results.push(bare(a, b).string())

      let bare_inferred: @{(A): A} = @{(x) => x}
      results.push(bare_inferred(a).string())

      let lambda: {(A, A): A} val = {(x: A, y: A): A => y} val
      results.push(lambda(a, b).string())

      let inferred: {(A): A} val = {(x) => x} val
      results.push(inferred(a).string())

      let array = {(x: A, y: A): Array[A] => [x; y]}
      for x in array(a, b).values() do
        results.push(x.string())
      end

      let tuple = {(p: (A, U8)): (U8, A) => (p._2, p._1)}
      (let n, let t) = tuple((a, 7))
      results.push(n.string() + t.string())

      let nested = {(x: A): A => let l = {(y: A): A => y}; l(x)}
      results.push(nested(a).string())

      let narrowed_again = {(x: A): String =>
        iftype A <: Stringable val then x.string() else "none" end
      }
      results.push(narrowed_again(a))

      let written_capture = {()(c: A = a, s: String = c.string())
        : (A, String)
      =>
        (c, s)
      }
      (let c, let s) = written_capture()
      results.push(c.string() + s)

      let inferred_capture = {()(c = a): String => c.string() + b.string()}
      results.push(inferred_capture())

      let holder: Holder[A] =
        object val is Holder[A]
          let _a: A = a
          fun get(): A => _a
        end
      results.push(holder.get().string())

      let partial = object val
        fun get(x: A): A => let l = Id~apply[A](x); l()
      end
      results.push(partial.get(b).string())

      out.print(" ".join(results.values()))
    else
      out.print("not Stringable")
    end

class val NotStringable

actor Main
  new create(env: Env) =>
    Literals[U8].run(1, 2, env.out)
    Literals[String].run("a", "b", env.out)
    Literals[Name].run(Name("n"), Name("m"), env.out)
    Literals[(U8 | String)].run(3, "c", env.out)
    Literals[Bool].run(true, false, env.out)
    Literals[NotStringable].run(NotStringable, NotStringable, env.out)
