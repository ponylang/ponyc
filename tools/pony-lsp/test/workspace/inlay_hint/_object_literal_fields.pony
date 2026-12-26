class _ObjectLiteralFields
  """
  Inlay hints for object literal fields (`let` and `var`), lambda captures, and
  multi-line initialisers must skip synthetic lowering bindings while keeping
  hints on locals inside initialisers and after the literal.
  """
  fun box demo(): U32 val =>
    let o = object
      let a: U32 val = 10
      var v: U32 val = a + 1
      let b: U32 val =
        (
          let tmp = v + 1
          tmp + 2
        )
      fun box get(): U32 val => a + b
    end
    let f = {()(c = o.get()): U32 val => c }
    let after = f()
    let g = {()(after): U32 val => after }
    let h = {(): U32 val => {(): U32 val => after + g() }() }
    h()
