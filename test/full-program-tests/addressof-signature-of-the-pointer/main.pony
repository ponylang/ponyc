use "lib:addressof-signature-of-the-pointer-additional"

// The types of the function pointers for the first two name type parameters, so
// those two are variadic in C.
use @addressof_signature_number[U64](self: Any tag, ...)
use @addressof_signature_object[(U64 | (C box, U64) | None)](self: Any tag,
  ...)
use @addressof_signature_bare[(U64 | None)](fn: @{(): (U64 | None)})
use @addressof_signature_word[U64](
  fn: @{((U64 | U64 box)): (U64 | U64 box)}, n: U64)

// C calls each function pointer with the signature in its type. The method that
// runs has another one: it returns a number or a tuple where the pointer returns
// an object, or the other way around.

class C

interface Narrow
  fun box get[B: Any val](): U64

class val GuardOnMethod
  fun box get[B: Any val](): U64 iftype B <: String => 11
  fun box get[B: Any val](): U64 => 12

class val WideDefault[X: Any val]
  fun box get[B: Any val](): U64 iftype X <: U8 => 13
  fun box get[B: Any val](): (U64 | None) => None

class val GuardOnClass[X: Any #any]
  fun box get(): U64 iftype X <: String => 21
  fun box get(): U64 iftype X <: C val => 22
  fun box get(): U64 => 23
  fun @bare(): U64 iftype X <: String => 25
  fun @bare(): U64 => 26

class val Wide[X: Any val]
  fun box get(): U64 iftype X <: U8 => 24
  fun box get(): (U64 | None) => None
  fun @bare(): U64 iftype X <: U8 => 27
  fun @bare(): (U64 | None) => None

class Viewed
  let c: C ref = C
  fun box get(): (this->C ref, U64) => (c, 31)

class WideTuple[X: Any val]
  fun box get(): (C val, U64) iftype X <: U8 => (recover val C end, 32)
  fun box get(): ((C box, U64) | None) => None

// A union with this one has a result that isn't a tuple.
class NoTuple
  fun box get(): ((C box, U64) | None) => None

interface First[X: Any val]
  fun box get(): U64 iftype X <: String => 1
  fun box get(): U64 => 1

interface Second[X: Any val]
  fun box get(): U64 iftype X <: String => 1
  fun box get(): (U64 | None) => 1

class Both is (First[String] & Second[String])
  fun box get(): U64 => 51

class K

class Holder
  let f: (Viewed | WideTuple[U8] | NoTuple)

  new create(f': (Viewed | WideTuple[U8] | NoTuple)) => f = f'

  fun box field(): U64 =>
    Take.number(@addressof_signature_object(f, addressof f.get))

  fun box this_in_type_argument(
    x: (GuardOnClass[this->C ref] | Wide[U8])): U64
  =>
    Take.number(@addressof_signature_object(x, addressof x.get))

// Each type in the signature is the machine word U64.
primitive Word
  fun @add(x: (U64 | U64 box)): (U64 box | U64) => x + 60

primitive Take
  fun number(x: (U64 | (C box, U64) | None)): U64 =>
    match x
    | let n: U64 => n
    | (_, let n: U64) => n
    | None => 0
    end

  fun type_parameter_member[A: (Narrow val & WideDefault[U8])](
    x: (A | GuardOnMethod)): U64
  =>
    @addressof_signature_number(x, addressof x.get[U8])

  fun open_type_argument[B: Any val](x: (GuardOnClass[B] | Wide[U8])): U64 =>
    number(@addressof_signature_object(x, addressof x.get))

  fun bare_function[B: Any val](x: (GuardOnClass[B] | Wide[U8])): U64 =>
    number(@addressof_signature_bare(addressof x.bare))

  fun field(x: Holder val): U64 =>
    x.field()

  fun viewpoint[V: C #read](
    x: (V->Viewed ref | WideTuple[U8] val | NoTuple val)): U64
  =>
    number(@addressof_signature_object(x, addressof x.get))

  fun tuples(x: (Viewed ref | WideTuple[U8] ref | NoTuple ref)): U64 =>
    number(@addressof_signature_object(x, addressof x.get))

  // Both members of each intersection are the same type with these type
  // arguments.
  fun intersection_member[V: K #read, A: Any val, B: Any val](
    x: ((V->First[A] ref & V->First[B] ref) | Wide[U8] box)): U64
  =>
    number(@addressof_signature_object(x, addressof x.get))

  fun intersection[V: K #read, A: Any val, B: Any val](
    x: (V->Second[A] ref & V->Second[B] ref)): U64
  =>
    number(@addressof_signature_object(x, addressof x.get))

actor Main
  new create(env: Env) =>
    let both: Both val = recover val Both end
    let results = [as U64:
      Take.type_parameter_member[WideDefault[U8]](WideDefault[U8])
      Take.type_parameter_member[WideDefault[U8]](GuardOnMethod)
      Take.open_type_argument[String](GuardOnClass[String])
      Take.open_type_argument[U16](GuardOnClass[U16])
      Take.open_type_argument[String](Wide[U8])
      Take.bare_function[String](GuardOnClass[String])
      Take.bare_function[String](Wide[U8])
      Take.field(recover val Holder(Viewed) end)
      Take.field(recover val Holder(WideTuple[U8]) end)
      Holder(Viewed).this_in_type_argument(GuardOnClass[C ref])
      Holder(Viewed).this_in_type_argument(Wide[U8])
      Take.viewpoint[C val](recover val Viewed end)
      Take.viewpoint[C val](recover val WideTuple[U8] end)
      Take.tuples(Viewed)
      Take.tuples(WideTuple[U8])
      Take.intersection_member[K val, String, String](both)
      Take.intersection_member[K val, String, String](Wide[U8])
      Take.intersection[K val, String, String](both)
      @addressof_signature_word(addressof Word.add, 1)
      @addressof_signature_word(Word~add(), 2)
      @addressof_signature_word(
        @{(x: (U64 box | U64)): (U64 | U64 box) => x + 60}, 3)
    ]

    for n in results.values() do
      env.out.print(n.string())
    end
