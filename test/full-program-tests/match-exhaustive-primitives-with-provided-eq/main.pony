// Each primitive's eq comes from a trait, and takes the primitive. So the case
// for a primitive takes it, and the matches are exhaustive.
trait E
  fun eq(that: E box): Bool => this is that
  fun ne(that: E box): Bool => not eq(that)
trait val Default[T: Default[T] val]
  fun eq(that: T): Bool => this is that
primitive X is E
primitive Y is E
primitive Z is Default[Z]
primitive W is Default[W]

actor Main
  let _env: Env
  new create(env: Env) =>
    _env = env
    f(X); f(Y); g(Z); g(W)
    h((Z, true)); h((W, false)); h((W, true))

  fun f(x: (X | Y)) =>
    match \exhaustive\ x
    | X => _env.out.print("x")
    | Y => _env.out.print("y")
    end
  fun g(x: (Z | W)) =>
    match \exhaustive\ x
    | Z => _env.out.print("z")
    | W => _env.out.print("w")
    end
  fun h(x: ((Z | W), Bool)) =>
    match \exhaustive\ x
    | (Z, _) => _env.out.print("z_")
    | (W, false) => _env.out.print("wf")
    | (_, true) => _env.out.print("_t")
    end
