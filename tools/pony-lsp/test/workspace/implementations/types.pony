class Direct is Parent
  fun value(): U32 => 1

class Indirect is (Middle & Reads)
  fun value(): U32 => 2

class Structural
  fun value(): U32 => 9
  fun marker(): Bool => false
class First is Default
class Second is Default

actor Receiver is Parent
  fun value(): U32 => 4

class Special[A] is Group[A]
  fun kind(): U32 iftype A <: U8 => 2

actor Mail is Notice
  be /* 😀 */ send() => None

class Override is Default
  fun value(): U32 => 5

primitive ReadOnly is Reads
  fun value(): U32 => 7

struct Record is Scored
  fun mark(): U32 => 2

class Example
  fun get(): U32 => 3

class Unlike
  fun get(x: U8): U32 => x.u32()

class Constant
  fun apply(): U32 => 1

struct Raw
  fun get(): U32 => 1
