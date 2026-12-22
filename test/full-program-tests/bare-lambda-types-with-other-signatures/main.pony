// `add` takes a machine word and `unwrap` takes a pointer, and so do the two
// callbacks. `number` returns a machine word and `maybe` returns a pointer.
// Neither of a pair is used as the type of the other.
trait val T1
trait val T2 is T1
class val C is T2

class Box
  var n: U32 = 8

primitive Callbacks
  fun @number(f: @{(U32): U32}): U32 => f(5)
  fun @maybe(f: @{((U32 | None)): U32}): U32 => f(None)

// A class whose bare lambda has another signature isn't a HasCallback.
interface val HasCallback
  fun callback(): @{(String): Any val}

class val Exact
  fun callback(): @{(String): Any val} => @{(s: String): Any val => s}

class val Narrower
  fun callback(): @{(String): String} => @{(s: String): String => s}

primitive Pick
  // The two branches are equivalent to the result type, but written
  // differently.
  fun apply(first: Bool): @{(T2): U32} =>
    if first then
      @{(x: T2): U32 => 1}
    else
      @{(x: (T1 & T2)): U32 => 2}
    end

actor Main
  new create(env: Env) =>
    let add: @{(U32): U32} = @{(x: U32): U32 => x + 1}
    let unwrap = @{(x: (U32 | None)): U32 =>
      match x
      | let n: U32 => n
      | None => 0
      end
    }
    env.out.print("locals: " + add(5).string() + " " + unwrap(7).string())

    let number = @{(x: U32, s: String): U32 => x}
    let maybe: @{(U32, String): (U32 | None)} =
      @{(x: U32, s: String): (U32 | None) => None}
    env.out.print("results: " + number(3, "").string() + " " +
      match maybe(4, "")
      | let n: U32 => n.string()
      | None => "none"
      end)

    env.out.print("callbacks: " +
      Callbacks.number(@{(x: U32): U32 => x + 1}).string() + " " +
      Callbacks.maybe(@{(x: (U32 | None)): U32 =>
        match x
        | let n: U32 => n
        | None => 9
        end
      }).string())

    // Each lambda is equivalent to the type of its local, but written
    // differently.
    let pair: @{((U32, (T1 & T2))): U32} = @{(p: (U32, T2)): U32 => p._1}
    let boxed: @{((Box ref | Box box)): U32} = @{(b: Box box): U32 => b.n}
    env.out.print("equivalent: " + pair((3, C)).string() + " " +
      boxed(Box).string())

    env.out.print("branches: " + Pick(true)(C).string() + " " +
      Pick(false)(C).string())

    for x in [as Any val: Exact; Narrower].values() do
      match x
      | let h: HasCallback => env.out.print("match: yes")
      else
        env.out.print("match: no")
      end
    end
