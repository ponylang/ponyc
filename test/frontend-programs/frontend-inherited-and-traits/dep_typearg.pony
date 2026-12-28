use d = "./dep"

class IT02Runner is d.IT02Gen
  fun tag hello(): None => None

primitive IT02Run
  fun apply(out: _SyncOut) =>
    IT02Runner.hello()
    out.push("default-typearg-aliased-use", "ok")
