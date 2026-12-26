// The compiler can't decide whether Two and Three are related: each method of
// the interfaces uses ever larger type arguments. A value in one of these
// unions can match one tuple or both. The answer changes how the garbage
// collector traces the object beside the bare lambda, so the union is an error.
// A few fields have no error, and only add a tuple type that the program uses.
//
// Each union has its own classes, so its error comes from its own tuples and
// not from a tuple of another union.
class W[A]

interface GrowTwo[A]
  fun f(): GrowTwo[W[A]]

interface GrowThree[A]
  fun f(): GrowThree[W[A]]

type Two is @{(GrowTwo[U8]): None}
type Three is @{(GrowThree[U8]): None}

class C1
class C2
class C3
class C4
class C5
class C6
class C7
class C8
class C9
class C10
class C11
class C13
class C14
class C15
class C16
class C17
class C18
class C19
class C20
class C21
class C22
class C23
class C24

struct S1
struct S2
struct S3

interface GrowFour[A]
  fun f(): GrowFour[W[A]]

type Four is @{(GrowFour[U8]): None}

interface I
  fun o(): U8 => 1

interface J
  fun p(): U8 => 1

class Both1 is (I & J)
class Both2 is (I & J)
class Both3 is (I & J)
class Both4 is (I & J)
class Both5 is (I & J)
class Both6 is (I & J)
class Both7 is (I & J)
class Both8 is (I & J)
class Both9 is (I & J)

// The compiler takes the first two as one type.
interface Gives1
  fun g(): GrowTwo[U8]

interface Gives2
  fun g(): GrowTwo[U8]

interface GivesOther
  fun g(): GrowThree[U8]

// Each of these can be in only one tuple of a union.
class OnlyI1 is I
class OnlyI2 is I
class OnlyJ1 is J
class OnlyJ2 is J

actor Main
  // Opaque if both tuples match, and otherwise mutable.
  var _ref_or_tag: ((Two, C1 ref) | (Three, C1 tag) | None) = None

  // Mutable if both tuples match, and otherwise immutable for a
  // (Three, C2).
  var _ref_or_val: ((Two, C2 ref) | (Three, C2 val) | None) = None

  // The bare lambda or the object is in a nested tuple.
  var _bare_in_nested:
    (((Two, U8), C3 ref) | ((Three, U8), C3 tag) | None) = None
  var _object_in_nested:
    ((Two, (C4 ref, U8)) | (Three, (C4 tag, U8)) | None) = None

  var _struct: ((Two, S1 ref) | (Three, S1 tag) | None) = None
  var _nullable:
    ((Two, NullablePointer[S2] ref) | (Three, NullablePointer[S2] tag) | None) =
      None

  var _struct_in_nested:
    ((Two, (S3 ref, U8)) | (Three, (S3 tag, U8)) | None) = None

  // The last tuple can't hold a value with a bare lambda, so the C13 is never
  // opaque because of it.
  var _number_tuple:
    ((Two, C13 ref) | (Three, C13 val) | (U8, C13 tag) | None) = None

  // The object can be of each class that is an I and a J. The error names the
  // first one.
  var _interface:
    ((Two, (String | U8), I ref) | (Three, (String | U8), J tag) | None) = None

  // The object can be a C5 or a String.
  var _union_element:
    ((Two, (C5 ref | String)) | (Three, (C5 tag | String)) | None) = None

  // The union is an element of a tuple, where it's stored as a pointer.
  var _union_in_tuple:
    ((U8, ((Two, C6 ref) | (Three, C6 tag) | None)) | None) = None

  // A (Two, C7) can always be held as the first tuple, but the compiler can't
  // decide whether it can be the second one.
  var _beside_pointer:
    ((Pointer[None] tag, C7 ref) | (Three, C7 tag) | None) = None
  var _two: ((U8, (Two, C7 ref)) | None) = None

  // A bare lambda can be held as a Pointer[None], so a first element that is a
  // Pointer[None] matches both tuples.
  var _pointer_beside_bare:
    ( (Pointer[None] tag, Two, C9 ref)
    | (@{(): None}, Three, C9 tag)
    | None ) = None

  // A (Two, Pointer[None], C10) needs one answer for the first tuple and
  // another one for the second.
  var _two_answers:
    ( (Three, @{(String ref): None}, C10 ref)
    | (Four, @{(String val): None}, C10 tag)
    | None ) = None
  var _needs_answers: ((U8, (Two, Pointer[None] tag, C10 ref)) | None) = None

  // Whether Three and Four are related doesn't matter, because both tuples make
  // the C11 mutable. The error has to name Two and one of the others.
  var _third_tuple:
    ((Three, C11 ref) | (Two, C11 tag) | (Four, C11 ref) | None) = None

  // The C14 of a (Three, (C14, U8)) is opaque if the first tuple matches,
  // because then both of its members do.
  var _two_members:
    ( (Two, ((Any ref, U8) | (C14 tag, U8) | None))
    | (Three, ((Any ref, U8) | None))
    | None ) = None
  var _member: ((C14, U8) | None) = None

  // The tuples with a C16 have no conflict, and those with a C17 have one.
  var _second_class:
    ( (Two, (C15 ref | String), (C16 ref | C17 ref))
    | (Three, (C15 ref | String), C16 ref)
    | (Three, (C15 tag | String), C17 ref)
    | None ) = None

  // Each error names the types in its own union.
  var _own_type1:
    ((@{(Gives1): None}, C18 ref) | (@{(GivesOther): None}, C18 tag) | None) =
      None
  var _own_type2:
    ((@{(Gives2): None}, C19 ref) | (@{(GivesOther): None}, C19 tag) | None) =
      None

  // A tuple type that includes the other one stores this union without a box.
  // The C21 is in a union below it.
  let _in_place:
    ( (Pointer[None] tag, C20 ref, ((Two, C21 ref) | (Three, C21 tag) | None))
    | (Two, C20 tag, ((Two, C21 ref) | (Three, C21 tag) | None)) ) =
      (Pointer[None], C20, None)

  // The program uses the elements of this array.
  let _array: Array[((Two, C22 ref) | (Three, C22 tag) | None)] =
    Array[((Two, C22 ref) | (Three, C22 tag) | None)]

  // For a second element with a Two and a C24, the first two tuples match for
  // certain, so the C23 is opaque. For one with a Two and a String, the second
  // tuple matches only if Two and Three are related. The rows of the check for
  // the C23 differ only in the pairs that they need.
  var _two_values:
    ( ( (C23 ref | String),
        ( (Pointer[None] tag, (C24 | I64))
        | (Pointer[None] tag, (String | I32))
        | None ) )
    | ( (C23 tag | String),
        ((Two, (C24 | I64)) | (Three, C24) | (Three, String) | None) )
    | ((C23 ref | I16), ((Three, C24) | (Three, String) | None))
    | None ) = None
  var _with_string: ((Two, (String | I32)) | (Three, String) | None) = None

  new create(env: Env) =>
    _array.push(None)
    OnlyI1
    OnlyI2
    OnlyJ1
    OnlyJ2
    Both1
    Both2
    Both3
    Both4
    Both5
    Both6
    Both7
    Both8
    Both9
    C5
    C15
    C16
    C17
    C23
    C24
    receive("")

  be receive(x: ((Two, C8 val) | (Three, C8 tag) | String)) =>
    None
