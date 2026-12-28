use p = "./pkg"

class IT12Foo is p.IT12T
  fun name(): String => "foo"

primitive IT12Run
  fun apply(out: _SyncOut) =>
    if IT12Foo.f[U8](3) != "foo3" then out.exit("inherited-method-typeparam-named-like-other-package-type", 1); return end
    if IT12Foo.g[U8](4) != "4" then out.exit("inherited-method-typeparam-named-like-other-package-type", 2); return end
    let o = object is p.IT12T end
    if o.g[U8](5) != "5" then out.exit("inherited-method-typeparam-named-like-other-package-type", 3); return end
    out.push("inherited-method-typeparam-named-like-other-package-type", "ok")
