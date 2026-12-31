trait Parent
  fun value(): U32

trait Middle is Parent

interface Reads
  fun value(): U32
  fun marker(): Bool => true
trait Default is Parent
  fun value(): U32 => 3

trait Lonely
  fun value(): U32 => 5

primitive Check
  fun parent(x: Parent): U32 => x.value()
  fun middle(x: Middle): U32 => x.value()
  fun concrete(x: Direct): U32 => x.value()
  fun reader(x: Reads): U32 => x.value()

trait Group[A]
  fun kind(): U32 => 1

interface tag Notice
  be send()

primitive Reader
  fun call(x: (Parent | Reads)): U32 => x.value()

trait Scored
  fun mark(): U32 => 1

trait val Choice[X: Any val]
  fun pick[B: Any val](): (U8 | String) => U8(0)
  fun pick[B: Any val](): String iftype B <: U8 => "u8"
  fun pick[B: Any val](): U8 iftype X <: U8 => 42

primitive Always is Choice[U8]

trait Maker
  new iso create()

class Explicit is Maker
  new iso create() => None

class Implicit is Maker

interface Get[A]
  fun get(): A

primitive MakeGet
  fun apply(): Get[U8] val =>
    object
      fun get(): U8 => 1
    end

interface Thunk
  fun apply(): U32

primitive MakeThunk
  fun thunk(): Thunk val => {(): U32 => 1 }
