use c = "collections"

trait B09T[A: Any val]
  fun n(): String => "n"
  fun m(): B09T[Array[A] val] val =>
    object val is B09T[Array[A] val]
      fun n(): String =>
        let f = {(): USize => c.List[USize].>push(4).size() }
        "n" + f().string()
    end
primitive B09K
  fun mk(): B09T[U8] val => object val is B09T[U8] end
primitive B09Run
  fun apply(env: Env) => _P(env,
    "name-binding-lambda-in-nested-trait-literal-uses-alias-one-file",
    B09K.mk().m().m().n())

primitive B17Run
  fun apply(env: Env) => _P(env,
    "name-binding-main-alias-names-collections-package",
    (c.HashEq[U8].hash(3) == U8(3).hash()).string())
