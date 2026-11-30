// P provides Other and S, and gets _init() from T through S. T's _init has a
// ref receiver, which a primitive's _init can't have. Expects the error with
// a note pointing at S in P's provides list.
trait Other

trait T
  fun ref _init() => None

trait S is T

primitive P is (Other & S)

actor Main
  new create(env: Env) => None
