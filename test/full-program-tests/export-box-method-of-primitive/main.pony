use @pony_exitcode[None](code: I32)
use @call_direct[U8]()
use @call_inherited[U8]()
use @call_alias[U8]()
use @call_val[U8]()
use @call_tag[U8]()
use @call_specialization[U64]()
use @call_class[U8](receiver: BoxClass)
use @call_class_specialization[U64](receiver: GuardClass[Cell[String box] ref])
use @call_struct_specialization[U64](
  receiver: GuardStruct[Cell[String box] ref])
use @call_actor_specialization[U64](receiver: Main)

// When C calls a `fun box` method, `this` is val for a primitive, and box for a
// class, struct or actor.

primitive ThisViewpoint
  fun is_val[A: String #read](): U8 =>
    iftype A <: String val then 1 else 2 end

trait Inherited
  fun box inherited(): U8 => ThisViewpoint.is_val[this->String ref]()

primitive \c_api\ BoxPrimitive is Inherited
  fun box direct(): U8 => ThisViewpoint.is_val[this->String ref]()
  fun val as_val(): U8 => 3
  fun tag as_tag(): U8 => 4

type \c_api\ BoxAlias is BoxPrimitive

class Cell[A: Any #any]

// `this` selects the specialization. In C, the default method of GuardPrimitive
// returns a void*, and the other one returns a uint64_t.
primitive GuardPrimitive[A: Any #any]
  fun box select(): Any val => None
  fun box select(): U64 iftype A <: Cell[this->String ref] ref => 5

type \c_api\ GuardVal is GuardPrimitive[Cell[String val] ref]

// This guard is only true if `this` is box.
trait Guard[A: Any #any]
  fun box select(): (U64 | None) => None
  fun box select(): U64 iftype A <: Cell[this->String ref] ref => 6

class GuardClass[A: Any #any] is Guard[A]
  new create() => None

type \c_api\ ClassBox is GuardClass[Cell[String box] ref]

struct GuardStruct[A: Any #any]
  new create() => None

  fun box select(): (U64 | None) => None
  fun box select(): U64 iftype A <: Cell[this->String ref] ref => 7

type \c_api\ StructBox is GuardStruct[Cell[String box] ref]

class \c_api\ BoxClass
  new create() => None

  fun box direct(): U8 => ThisViewpoint.is_val[this->String ref]()

actor \c_api\ Main is Guard[Cell[String box] ref]
  new create(env: Env) =>
    if BoxPrimitive.direct() != 1 then
      @pony_exitcode(1)
    elseif @call_direct() != 1 then
      @pony_exitcode(2)
    elseif @call_inherited() != 1 then
      @pony_exitcode(3)
    elseif @call_alias() != 1 then
      @pony_exitcode(4)
    elseif @call_val() != 3 then
      @pony_exitcode(5)
    elseif @call_tag() != 4 then
      @pony_exitcode(6)
    elseif @call_class(BoxClass) != 2 then
      @pony_exitcode(7)
    elseif not selects_number() then
      @pony_exitcode(8)
    elseif @call_specialization() != 5 then
      @pony_exitcode(9)
    elseif
      @call_class_specialization(GuardClass[Cell[String box] ref]) != 6
    then
      @pony_exitcode(10)
    elseif
      @call_struct_specialization(GuardStruct[Cell[String box] ref]) != 7
    then
      @pony_exitcode(11)
    elseif @call_actor_specialization(this) != 6 then
      @pony_exitcode(12)
    end

  fun tag selects_number(): Bool =>
    let selected: Any val = GuardPrimitive[Cell[String val] ref].select()
    match selected
    | let n: U64 => n == 5
    else false
    end
