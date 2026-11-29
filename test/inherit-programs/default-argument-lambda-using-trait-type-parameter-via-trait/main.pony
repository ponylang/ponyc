// A trait's default argument is a lambda that uses the trait's type parameter
// A. It is checked once in T, and C, which is T[U8], uses the class it makes.
// The program calls show(1) through a T[U8] reference to C; expects "x:1".
trait T[A: Stringable val]
  fun show(a: A, f: {(A): String} val = {(x: A): String => "x:" + x.string()}): String =>
    f(a)

class C is T[U8]

actor Main
  new create(env: Env) =>
    let t: T[U8] = C
    env.out.print(t.show(1))
