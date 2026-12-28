use collections = "collections"

trait SC08Greeting
  fun hello(out: _SyncOut) =>
    let hi = collections.Map[String, String]
    hi.insert("hello", "world!")
    try out.push("trait-default-body-aliased-use", hi("hello")?) end
