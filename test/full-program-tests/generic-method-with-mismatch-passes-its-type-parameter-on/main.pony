// Each call of `step` gives an interface whose type arguments name the type
// parameters of the last two calls, and the constraint of its own type
// parameter names the one from the call before last. If those two were the same
// type parameter, it would be in its own constraint. The second `step` of
// Stepper returns a String where Steps returns a Y, so a Stepper isn't a Steps.

interface val Named
  fun name(): String

interface val Other
  fun other(): String

interface val Steps[Q: Any val, R: Any val]
  fun step[Z: (R | Named), Y: Z](y: Y): (Any val, Steps[Z, Q])
  fun step[Z: (R | Named), Y: Z](y: Y): (Y, Steps[Z, Q]) iftype Y <: Other

class val Stepper[Q: Any val, R: Any val]
  new val create() => None

  fun step[Z: (R | Named), Y: Z](y: Y): (Any val, Stepper[Z, Q]) =>
    ("default", Stepper[Z, Q])

  fun step[Z: (R | Named), Y: Z](y: Y): (String, Stepper[Z, Q])
    iftype Y <: Other
  =>
    ("other", Stepper[Z, Q])

actor Main
  new create(env: Env) =>
    let steps: Steps[U8, U16] = Stepper[U8, U16]
