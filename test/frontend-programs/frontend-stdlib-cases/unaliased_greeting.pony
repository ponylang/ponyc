use "collections"

trait SC11Greeting
  fun hello(out: _SyncOut) =>
    let hi = Map[String, String]
    hi.insert("hello", "world!")
    try out.push("trait-default-body-unaliased-use", hi("hello")?) end
