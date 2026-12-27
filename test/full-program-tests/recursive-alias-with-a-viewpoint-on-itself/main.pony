// S puts a viewpoint on itself. In the type arguments, `box->S` is the same
// type each time S is expanded, so one object matches both spellings of its
// type.

type S is (Array[Array[box->S]] | String)

class W[X: Any #any]

// C's guard has the same type as T's, so C's body replaces that of T.
trait T
  fun f[A: Any val](): U8
  fun f[A: Any val](): U8 iftype A <: W[box->S] val => 1

class C is T
  fun f[A: Any val](): U8 => 2
  fun f[A: Any val](): U8
    iftype A <: W[(Array[Array[box->S]] box | String)] val => 3

actor Main
  new create(env: Env) =>
    let leaf: S = "leaf"
    let inner: Array[box->S] = [leaf; "x"]
    let s: S = [inner; Array[box->S]]
    env.out.print("depth " + depth(s).string())

    let body: (Array[Array[box->S]] | String) = s

    match body
    | let a: Array[Array[box->S]] =>
      env.out.print("array of " + a.size().string())
    | let x: String => env.out.print(x)
    end

    let any: Any ref = Array[Array[box->S]]

    match any
    | let a: Array[Array[(Array[Array[box->S]] box | String)]] =>
      env.out.print("same type")
    else
      env.out.print("other type")
    end

    // Array[S] isn't Array[box->S].
    match any
    | let a: Array[Array[S]] => env.out.print("same type")
    else
      env.out.print("other type")
    end

    env.out.print("body " + C.f[W[box->S] val]().string())

  fun depth(s: box->S): USize =>
    match s
    | let a: Array[Array[box->S]] box =>
      var n: USize = 1
      for x in a.values() do
        for y in x.values() do n = n + depth(y) end
      end
      n
    | let x: String => 1
    end
