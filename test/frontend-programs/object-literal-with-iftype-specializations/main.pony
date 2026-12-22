// An object literal can define an unguarded method and `iftype`
// specializations of it. A call selects between them as it does for a class.
use @pony_exitcode[None](code: I32)

interface val Named
  fun name[A: Any val](): String
  fun name[A: Any val](): String iftype A <: U8

trait val Numbered[A: Any val]
  fun number(): U32 => 1
  fun number(): U32 iftype A <: U8 => 2

trait val Titled
  fun title[A: Any val](): String => "trait"

trait val Maker
  fun make(): Named =>
    object val is Named
      fun name[A: Any val](): String => "other from trait"
      fun name[A: Any val](): String iftype A <: U8 => "U8 from trait"
    end

primitive Provides is Maker
  fun plain(): String =>
    let o = object
      fun name[A: Any val](): String => "other"
      fun name[A: Any val](): String iftype A <: U8 => "U8"
      fun name[A: Any val](): String iftype A <: U16 => "U16"
    end
    o.name[U8]() + " " + o.name[U16]() + " " + o.name[U32]()

  fun as_interface(): String =>
    let o: Named = object is Named
      fun name[A: Any val](): String => "other"
      fun name[A: Any val](): String iftype A <: U8 => "U8"
    end
    o.name[U8]() + " " + o.name[U16]()

  fun replaces_plain_method(): String =>
    let o = object val is Titled
      fun title[A: Any val](): String => "other"
      fun title[A: Any val](): String iftype A <: U8 => "U8"
    end
    o.title[U8]() + " " + o.title[U16]()

  fun replaces_inherited[A: Any val](): U32 =>
    let o: Numbered[A] = object val is Numbered[A]
      fun number(): U32 => 3
      fun number(): U32 iftype A <: U16 => 4
    end
    o.number()

  fun captures(n: U32): U32 =>
    let o = object
      let field: U32 = n * 10
      fun get[A: Any val](): U32 => n
      fun get[A: Any val](): U32 iftype A <: U8 => field
      fun both(): U32 => get[U8]() + get[U16]()
    end
    o.both()

  fun nested(n: U32): U32 =>
    let o = object
      fun outer[A: Any val](): U32 => n
      fun outer[A: Any val](): U32 iftype A <: U8 =>
        let inner = object
          fun get[B: Any val](): U32 => n
          fun get[B: Any val](): U32 iftype B <: U8 => n * 10
        end
        inner.get[U8]() + inner.get[U16]()
    end
    o.outer[U8]() + o.outer[U16]()

  fun default_argument(
    named: Named =
      object val is Named
        fun name[A: Any val](): String => "other"
        fun name[A: Any val](): String iftype A <: U8 => "U8"
      end)
    : String
  =>
    named.name[U8]() + " " + named.name[U16]()

  fun constructor(): U32 =>
    let o = object
      new make[A: Any val]() => None
      new make[A: Any val]() iftype A <: U8 => None
      fun get(): U32 => 1
    end
    let made: Any val = o.make[U8]()
    if made is o then o.get() else 0 end

class HasField
  let named: Named =
    object val is Named
      fun name[A: Any val](): String => "other"
      fun name[A: Any val](): String iftype A <: U8 => "U8"
    end

actor Main
  var _calls: U32 = 0

  new create(env: Env) =>
    let named = Provides.make()
    let field: Named = HasField.named

    if
      (Provides.plain() == "U8 U16 other") and
      (Provides.as_interface() == "U8 other") and
      (Provides.replaces_plain_method() == "U8 other") and
      (Provides.replaces_inherited[U8]() == 3) and
      (Provides.replaces_inherited[U16]() == 4) and
      (Provides.captures(2) == 22) and
      (Provides.nested(2) == 24) and
      (Provides.default_argument() == "U8 other") and
      (Provides.constructor() == 1) and
      (named.name[U8]() == "U8 from trait") and
      (named.name[U16]() == "other from trait") and
      (field.name[U8]() == "U8") and
      (field.name[U16]() == "other")
    then
      let main: Main = this
      let sender = object tag
        be send[A: Any val]() => main.called(1)
        be send[A: Any val]() iftype A <: U8 => main.called(10)
      end
      sender.send[U8]()
      sender.send[U16]()
    else
      @pony_exitcode(1)
    end

  be called(n: U32) =>
    _calls = _calls + n

    if _calls == 11 then
      @pony_exitcode(42)
    end
