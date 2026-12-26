// `ponyc` keeps one type for Box[S iso] and Box[S iso^], but the type argument
// of a call on the one is outside the constraint of the other. The methods that
// can run have to be compiled whichever it saw first.
use e = "ephemeral_first"
use i = "iso_first"

actor Main
  new create(env: Env) =>
    i.IsoFirst(env)
    e.EphemeralFirst(env)
