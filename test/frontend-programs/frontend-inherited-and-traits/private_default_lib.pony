use lib = "lib"

primitive IT34Run
  fun apply(out: _SyncOut) =>
    lib.IT34Public.apply[U8]()
    out.push("private-type-as-default-argument-in-public-function", "ok")
