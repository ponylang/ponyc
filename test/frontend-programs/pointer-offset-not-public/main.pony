// Code outside builtin has no unchecked way to offset a pointer: Pointer
// has no public offset, _tag_offset is private, and cpointer takes no
// argument.
actor Main
  new create(env: Env) =>
    let a: Array[U8] = [1; 2; 3]
    let p = a.cpointer().offset(3)
    let q = a.cpointer(3)
    let r = "abc".cpointer(3)
    let s = a.cpointer()._tag_offset(3)
