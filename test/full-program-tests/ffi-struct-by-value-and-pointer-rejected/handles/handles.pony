use @file_of[I64](h: Handle \by_value\)

struct Handle
  var file: I64 = 3

primitive FileOf
  fun apply(h: Handle): I64 => @file_of(h)
