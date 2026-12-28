use "lib:addressof-generic-method-additional"

// The function pointers for the first two have different types, so those two
// are variadic in C.
use @addressof_generic_call_method[I32](self: Any tag, value: I32, ...)
use @addressof_generic_call_float_method[F64](self: Any tag, value: F64, ...)
use @addressof_generic_call_bare[I32](fn: @{(I32): I32}, value: I32)

// The `add` and `add_float` methods below add this number to their result, so a
// pointer to the wrong instantiation returns the wrong sum.
primitive Offset
  fun apply[A: Any val](): I32 =>
    iftype A <: U8 then 1
    elseif A <: U16 then 2
    elseif A <: Array[U8] val then 3
    elseif A <: Array[U16] val then 4
    else 5
    end

trait val Adder
  fun add[A: Any val](value: I32): I32
  fun add_float[A: Any val](value: F64): F64

class val Tens is Adder
  fun add[A: Any val](value: I32): I32 => value + 10 + Offset[A]()

  fun add_float[A: Any val](value: F64): F64 =>
    value + 10 + Offset[A]().f64()

class val Twenties is Adder
  fun add[A: Any val](value: I32): I32 => value + 20 + Offset[A]()

  fun add_float[A: Any val](value: F64): F64 =>
    value + 20 + Offset[A]().f64()

primitive Bare
  fun @add[A: Any val](value: I32): I32 => value + 30 + Offset[A]()

primitive MethodTypeParam
  fun concrete[A: Any val](r: Tens): I32 =>
    @addressof_generic_call_method(r, 100, addressof r.add[A])

  fun concrete_float[A: Any val](r: Tens): F64 =>
    @addressof_generic_call_float_method(r, 100, addressof r.add_float[A])

  fun nested[A: Any val](r: Tens): I32 =>
    @addressof_generic_call_method(r, 100, addressof r.add[Array[A] val])

  fun dispatched[A: Any val](r: Adder): I32 =>
    @addressof_generic_call_method(r, 100, addressof r.add[A])

  fun dispatched_float[A: Any val](r: Adder): F64 =>
    @addressof_generic_call_float_method(r, 100, addressof r.add_float[A])

  fun bare_value[A: Any val](r: Bare): I32 =>
    @addressof_generic_call_bare(addressof r.add[A], 100)

  fun bare_type[A: Any val](): I32 =>
    @addressof_generic_call_bare(addressof Bare.add[A], 100)

class ClassTypeParam[A: Any val]
  fun concrete(r: Tens): I32 =>
    @addressof_generic_call_method(r, 100, addressof r.add[A])

class DefaultTypeArg[A: Any val]
  fun add[B: Any val = A](value: I32): I32 => value + 40 + Offset[B]()

  fun omitted(): I32 =>
    @addressof_generic_call_method(this, 100, addressof this.add)

trait val Base
  new val create()
  fun @base(value: I32): I32

class val Sixty is Base
  new val create() => None
  fun @base(value: I32): I32 => value + 60

class val Seventy is Base
  new val create() => None
  fun @base(value: I32): I32 => value + 70

class StaticTypeParam[A: Base]
  fun bare(): I32 =>
    @addressof_generic_call_bare(addressof A.base, 100)

class val Views
  fun add[A: Any #read](value: I32): I32 =>
    value + 50 + iftype A <: Array[U8] val then 1 else 2 end

class ThisViewTypeArg
  fun box viewed(r: Views): I32 =>
    @addressof_generic_call_method(r, 100, addressof r.add[this->Array[U8] ref])

actor Main
  let _env: Env

  new create(env: Env) =>
    _env = env

    check("concrete U8", MethodTypeParam.concrete[U8](Tens), 111)
    check("concrete U16", MethodTypeParam.concrete[U16](Tens), 112)
    check("concrete float U8",
      MethodTypeParam.concrete_float[U8](Tens).i32(), 111)
    check("concrete float U16",
      MethodTypeParam.concrete_float[U16](Tens).i32(), 112)
    check("nested U8", MethodTypeParam.nested[U8](Tens), 113)
    check("nested U16", MethodTypeParam.nested[U16](Tens), 114)
    check("dispatched U8 Tens", MethodTypeParam.dispatched[U8](Tens), 111)
    check("dispatched U16 Tens", MethodTypeParam.dispatched[U16](Tens), 112)
    check("dispatched U8 Twenties", MethodTypeParam.dispatched[U8](Twenties),
      121)
    check("dispatched U16 Twenties", MethodTypeParam.dispatched[U16](Twenties),
      122)
    check("float U8 Tens",
      MethodTypeParam.dispatched_float[U8](Tens).i32(), 111)
    check("float U16 Tens",
      MethodTypeParam.dispatched_float[U16](Tens).i32(), 112)
    check("float U8 Twenties",
      MethodTypeParam.dispatched_float[U8](Twenties).i32(), 121)
    check("float U16 Twenties",
      MethodTypeParam.dispatched_float[U16](Twenties).i32(), 122)
    check("bare value U8", MethodTypeParam.bare_value[U8](Bare), 131)
    check("bare value U16", MethodTypeParam.bare_value[U16](Bare), 132)
    check("bare type U8", MethodTypeParam.bare_type[U8](), 131)
    check("bare type U16", MethodTypeParam.bare_type[U16](), 132)
    check("class U8", ClassTypeParam[U8].concrete(Tens), 111)
    check("class U16", ClassTypeParam[U16].concrete(Tens), 112)
    check("default U8", DefaultTypeArg[U8].omitted(), 141)
    check("default U16", DefaultTypeArg[U16].omitted(), 142)

    check("static Sixty", StaticTypeParam[Sixty].bare(), 160)
    check("static Seventy", StaticTypeParam[Seventy].bare(), 170)

    let as_val: ThisViewTypeArg val = recover val ThisViewTypeArg end
    let as_ref: ThisViewTypeArg ref = ThisViewTypeArg
    check("this view val", as_val.viewed(Views), 151)
    check("this view ref", as_ref.viewed(Views), 152)

  fun check(name: String, actual: I32, expected: I32) =>
    if actual != expected then
      _env.exitcode(1)
      _env.out.print(
        name + ": expected " + expected.string() + ", got " + actual.string())
    end
