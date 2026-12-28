trait IT39Greeting is IT39HasHello
  fun hello(out: _SyncOut) =>
    var msg: String = "hello"
    msg = msg + " world"
    out.push("trait-default-body-of-abstract-method-var", msg)
