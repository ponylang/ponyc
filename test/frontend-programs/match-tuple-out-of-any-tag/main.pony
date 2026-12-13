// Matching a tuple out of Any tag would read elements that the garbage
// collector doesn't trace through the tag.
class Foo
  let x: U64 = 12345

actor Holder
  var _saved: Any tag = None
  new create() =>
    _saved = (Foo, USize(1))
    extract()

  be extract() =>
    match _saved
    | (let f: Foo tag, _) => None
    end

actor Main
  new create(env: Env) =>
    Holder
