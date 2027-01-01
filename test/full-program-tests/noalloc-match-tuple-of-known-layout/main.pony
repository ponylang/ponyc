// A match can copy an element of a tuple to a box, if the element is stored in
// place. Here the compiler knows the layout of each tuple, so it knows that
// these elements are objects. It leaves out the code to copy them, and the
// methods can be \noalloc\. This isn't in noalloc-match-union-of-tuples,
// because the tuple types here would make a method there allocate.

class val Key
  new val create() => None

primitive ReadKnownLayout
  fun \noalloc\ element(x: (Any val, (U64 | U16))): U8 =>
    match x
    | let c: ((((F64, None) | U128), U64) | F32) => 1
    else
      2
    end

  // The first element is a tuple, and its elements are the objects.
  fun \noalloc\ inner_tuple(key: Key): U8 =>
    let x: (Any val, Any val) = ((key, key), None)
    match x
    | let c: (((Any val, Any val), (None | Key)) | None) =>
      if c is None then 3 else 4 end
    else
      5
    end

actor Main
  new create(env: Env) =>
    let x: (Any val, (U64 | U16)) = (U128(5), U64(7))
    env.out.print(ReadKnownLayout.element(x).string())
    env.out.print(ReadKnownLayout.inner_tuple(Key).string())
