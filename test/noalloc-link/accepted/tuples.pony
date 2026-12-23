type StringAndNumber is (String, U64)
type MaybeAndNumber is ((String | None), U64)

// Elements that are numbers, or that can't be a number or a tuple, come out of
// a tuple in a union without boxing.
primitive Tuples
  fun \noalloc\ capture(x: (StringAndNumber | None)): U64 =>
    match x
    | let v: StringAndNumber => v._1.size().u64() + v._2
    | None => 0
    end

  fun \noalloc\ capture_maybe(x: (MaybeAndNumber | None)): U64 =>
    match x
    | let v: MaybeAndNumber => if v._1 is None then 0 else v._2 end
    | None => 0
    end

  fun \noalloc\ capture_elements(x: (MaybeAndNumber | None)): U64 =>
    match x
    | (let s: (String | None), let n: U64) => if s is None then 0 else n end
    | None => 0
    end

  fun \noalloc\ dont_care(x: ((Any val, U64) | None)): U64 =>
    match x
    | (let _: Any val, let n: U64) => n
    | None => 0
    end
