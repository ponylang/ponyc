use "collections"

trait SC10Greeting is SC10HasHello
  fun hello(out: _SyncOut) =>
    let hi = Map[String, String]
    hi.insert("hello", "world!")
    try out.push("trait-default-body-of-abstract-method", hi("hello")?) end
