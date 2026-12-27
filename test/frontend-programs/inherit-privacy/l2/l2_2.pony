use l = "../lib"

primitive _P43Y
  fun y(): String => "l2._Y"
// Do not reorder: P43X provides l.P43T2 before l.P43T3.
trait P43X is (l.P43T2[_P43Y] & l.P43T3[_P43Y])
primitive P43Run
  fun apply(c: P43X): String => c.bar(_P43Y)

primitive _P44Y
  fun y(): String => "l2._Y"
// Do not reorder: P44X provides l.P44T3 before l.P44T2.
trait P44X is (l.P44T3[_P44Y] & l.P44T2[_P44Y])
primitive P44Run
  fun apply(c: P44X): String => c.bar(_P44Y)

primitive _P60Y
  fun y(): String => "l2._Y secret"
trait P60G[A: Any val]
  fun make(): A
  fun get(): A => make()
trait val P60H is (l.P60T[P60H val] & P60G[_P60Y])
  fun make(): _P60Y => _P60Y
