// As trait-literal-own-body-error-in-iso-array, with U a class. ponyc reports
// only the literal's error.
class U
  fun m(): Array[Any val] iso^ => [object val fun t(): U8 => U16(1) as Array[U8] end]

actor Main
  new create(env: Env) => None
