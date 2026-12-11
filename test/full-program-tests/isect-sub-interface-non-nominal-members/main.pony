use @pony_exitcode[None](code: I32)

interface I
  fun f(): U8
  fun o(): U8

interface HasF
  fun f(): U8

trait A
  fun f(): U8 => 3

trait A2
  fun f(): U8 => 5

trait B
  fun o(): U8 => 7

type BB is B
type AA is (A | A2)

class C is (A & B)
  fun both(x: (this->A & this->B)): U8 => Via.via_box(x)

class C2 is (A2 & B)

primitive Via
  fun via(i: I): U8 => (i.f() * 10) + i.o()
  fun via_box(i: I box): U8 => (i.f() * 10) + i.o()
  fun param[T: HasF ref](x: (T & B)): U8 => via(x)

actor Main
  new create(env: Env) =>
    let alias_member: (A & BB) = C
    let union_member: (AA & B) = C2
    let c: C ref = C

    if (Via.via(alias_member) == 37) and (Via.via(union_member) == 57) and
      (Via.param[C](C) == 37) and (c.both(c) == 37)
    then
      @pony_exitcode(1)
    end
