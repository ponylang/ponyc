trait IT12T
  fun f[IT12Foo: Stringable val](x: IT12Foo): String =>
    let t: IT12T box = this
    t.name() + x.string()

  fun g[IT12Foo: Stringable val](x: IT12Foo): String =>
    let l = {(): String => x.string() }
    l()

  fun name(): String => "t"
