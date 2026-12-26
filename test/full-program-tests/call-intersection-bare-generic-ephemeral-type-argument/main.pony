// The type argument of a call on a TakesBox[S iso] is outside the constraint of
// a TakesBox[S iso^], and the other way around. The methods that can run have to
// be compiled whichever of the two types `ponyc` saw first.
use e = "ephemeral_first"
use i = "iso_first"

actor Main
  new create(env: Env) =>
    i.IsoFirst(env)
    e.EphemeralFirst(env)
