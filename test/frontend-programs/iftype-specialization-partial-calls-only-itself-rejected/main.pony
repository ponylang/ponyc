// The U8 specialization's only source of errors is a call that runs the U8
// specialization again, so it can never raise an error. Expects the "cannot
// raise an error" error at its `?`, with the recursive call named.
primitive P
  fun f[T: Any val](): U8 ? => error
  fun f[T: Any val](): U8 iftype T <: U8 ? => f[U8]()?

actor Main
  new create(env: Env) =>
    try P.f[U16]()? end
