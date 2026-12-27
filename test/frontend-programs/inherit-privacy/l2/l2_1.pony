primitive _P40Y
  fun y(): String => "l2._Y"
primitive P40Thing
  fun get(): _P40Y => _P40Y

primitive _P61Y
  fun y(): String => "l2._Y secret"
trait P61G[A: Any val]
  fun make(): A
  fun get(): A => make()
trait val P61Thing is P61G[_P61Y]
  fun make(): _P61Y => _P61Y
primitive P61Impl is P61Thing

primitive _P62Y
  fun y(): String => "l2._Y secret"
type P62PubY is _P62Y
primitive P62Thing
  fun get(): P62PubY => _P62Y

primitive _P63Y
  fun y(): String => "l2._Y secret"
trait P63G[A: Any val]
  fun mk(): A
  fun get(): A => mk()
primitive P63Thing is P63G[_P63Y]
  fun mk(): _P63Y => _P63Y

primitive _P64Y
  fun y(): String => "l2._Y secret"
trait P64G[A: Any val]
  fun make(): A
  fun get(): A => make()
trait P64H is P64G[_P64Y]
  fun make(): _P64Y => _P64Y
