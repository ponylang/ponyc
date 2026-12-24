class Foo

class Types
  let foo: Foo ref = Foo

  fun inferred(value: (Foo | None)) ? =>
    let a = foo
    var b = foo
    let c = [a; foo]
    let d = (value as Foo)

actor Main
  new create(env: Env) =>
    None
