use ".."

class OtherPublic is Marked
class _OtherPrivate is Marked

class _OtherCounted
  fun marks_counted(): U8 => 1

primitive Users
  fun apply(marked: Marked): Marked =>
    object is Marked
      let field: U8 = 1
    end
