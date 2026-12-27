trait Viewer[V: Item trn]
  fun plain(): V ? => error
  fun alias(): V! ? => error
  fun ephemeral(): V^ ? => error

class Holder[A: Item trn, B: Item trn] is Viewer[A->B]
  fun right(): A->B^ ? => error
  fun not_viewpoint(): A^ ? => error

class Item

class Cell[A]
  var item: A

  new create(a: A) =>
    item = consume a

primitive Locals
  fun aliased_twice[A: Item trn](cell: Cell[A] iso) =>
    let once = (consume cell).item
    let twice = once
    None

actor Main
  new create(env: Env) =>
    None
