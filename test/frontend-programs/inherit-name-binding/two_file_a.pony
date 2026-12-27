// Do not reorder or merge: omits `use c = "collections"` and sorts before
// two_file_b.pony.
primitive B10K
  fun mk(): B10T[U8] val => object val is B10T[U8] end
primitive B10Run
  fun apply(env: Env) => _P(env,
    "name-binding-lambda-in-nested-trait-literal-uses-alias-two-files",
    B10K.mk().m().m().n())
