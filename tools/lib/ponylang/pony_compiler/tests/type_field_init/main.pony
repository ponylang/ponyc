class Fields[A: Any val]
  let first: U64 = 2
  let second: U64 = first

  new create(arg: U64) =>
    let written = (arg; arg)

  new create(arg: U64) iftype A <: U8 =>
    None

actor Main
  new create(env: Env) =>
    let in_place = object let field: U64 = 3 end
    let moved =
      object
        let field: U64 = 4
        be run() => None
      end
