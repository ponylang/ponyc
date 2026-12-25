class Foo

class Types
  let foo: Foo ref = Foo

  fun inferred(value: (Foo | None)) ? =>
    let a = foo
    var b = foo
    let c = [a; foo]
    let d = (value as Foo)

  fun loop(values: Array[Foo]) =>
    for e in values.values() do
      e
    end

actor Main
  new create(env: Env) =>
    None
