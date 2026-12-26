// The method for a call through Converted puts the number in a box, and the
// optimizer removes the box. Nothing here is \noalloc\. The call is in this
// package, and a \noalloc\ method of another package makes it. With ThinLTO,
// that package has to see all of this.
interface val Converted
  fun converted(n: U128): U64

primitive Converted1
  fun converted(n: (U128 | None)): U64 =>
    match n | let n': U128 => n'.u64() + 1 else 0 end

primitive Converted2
  fun converted(n: (U128 | None)): U64 =>
    match n | let n': U128 => n'.u64() + 2 else 0 end

primitive Converted3
  fun converted(n: (U128 | None)): U64 =>
    match n | let n': U128 => n'.u64() + 3 else 0 end

primitive Converted4
  fun converted(n: (U128 | None)): U64 =>
    match n | let n': U128 => n'.u64() + 4 else 0 end

primitive Converted5
  fun converted(n: (U128 | None)): U64 =>
    match n | let n': U128 => n'.u64() + 5 else 0 end

primitive Convert
  fun \noinline\ apply(c: Converted, n: U128): U64 =>
    c.converted(n)
