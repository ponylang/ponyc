class ref Sample[A: #read]
  let data: U8 = 1

  fun box take(x: A, a: Any iso, b: Any trn, c: Any ref,
    d: Any val, e: Any box, f: Any tag): A =>
    // trn
    let refactor = "tag"
    let ch: U32 = 'val'
    let copy: /* iso /* ref */ */ A = x
    let y: /* 🚀 */ U8 val = data
    show(where n = y)
    copy

  fun show(n: U8) => None

class Resource
  new create() => None
  fun dispose() => None

primitive Exercise
  fun loop() =>
    with dispose = Resource do dispose.dispose() end
    let next = [U32(1)]
    for n in next.values() do n.string() end

class Sets[A: #send*, B: #any*, C: #send, D: #any, E: #alias, F: #share]

primitive Lambdas
  fun run() =>
    let outer: U32 = 1
    let f: {(U32): U32} = {(a)(outer) => a + outer }
    let g = {(b: U32): U32 => b }
    g(f(2))

class \nodoc /* /* \ */ iso */\ ref Demo
  fun array(item: Demo) =>
    let a = [as Demo: item]
    let b = [item]

interface Buildable
  new create()

class Build[T: Buildable ref]
  fun make(): T => T.create()
