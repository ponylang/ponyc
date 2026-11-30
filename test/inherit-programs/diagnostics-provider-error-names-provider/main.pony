// T's _init is ref, which is allowed in a trait, but not in the primitive P
// that is provided it. Expects one error at _init with a note naming P.
trait T
  fun ref _init() => None

primitive P is T

actor Main
  new create(env: Env) => None
