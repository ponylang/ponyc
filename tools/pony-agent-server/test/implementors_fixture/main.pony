use "users"

trait Marked
  fun mark(): U8 => 1

interface Counted
  fun marks_counted(): U8

class Public is Marked
class _Private is Marked

class _PrivateCounted
  fun marks_counted(): U8 => 1

primitive Literal
  fun apply(): Marked =>
    object is Marked
      let field: U8 = 1
    end

actor Main
  new create(env: Env) =>
    Users(Literal())
