use @sink[None](...)

interface tag _Grows[T: Any #any]
  fun tag go(y: U8): _Grows[_Grows[T]]

class _Item
  fun tag go(y: U8): _Item tag => this

trait _Store
  fun ref put(x: Any tag)

trait _Other
  fun tag put(x: Any tag)
  fun other()

trait _Get
  fun ref get(): (_Grows[None] tag | _Item ref)

trait _OtherGet
  fun tag get(): Any tag
  fun other()

interface val _Long[T: Any #any]
  fun add(y: U8): _Long[_Long[T]]

interface val _Longer[T: Any #any]
  fun add(y: U8): _Longer[_Longer[T]]

trait _Chosen[D: Any #any]
  fun ref get(): (_Grows[None] tag | _Item ref) iftype D <: U8
  fun ref get(): (_Item tag | _Grows[None] tag | String tag)

trait _Picks[D: Any #any]
  fun tag get(): U8 iftype D <: _Longer[None]
  fun tag get(): (U8 | U16)

primitive _Undecided
  fun call(r: (_Store iso & _Other iso), x: (_Grows[None] tag | _Item ref)) =>
    r.put(x)

  fun chain(r: _Store iso, x: (_Grows[None] tag | _Item ref)) =>
    (consume r).>put(x)

  fun result(r: (_Get iso & _OtherGet iso)) =>
    let z: Any tag = r.get()

  fun address(r: (_Get iso & _OtherGet iso)) =>
    @sink(addressof r.get)

  fun recovered(r: (_Store ref & _Other ref)) =>
    recover val
      let x: (_Grows[None] tag | _Item ref) = _Item
      r.put(x)
    end

  fun one_type(r: _Store iso, x: (_Grows[None] tag | _Item ref)) =>
    r.put(x)

  // Ponyc can't tell which of its methods _Picks[_Long[None]] uses, so this
  // takes the default method of _Chosen, which the receiver can call.
  fun unused(r: ((_Chosen[U8] iso & _OtherGet iso) | _Picks[_Long[None]] iso))
  =>
    let z: Any tag = r.get()

trait _Two
  fun ref two(x: (_Grows[None] tag | _Item ref), y: _Item ref)

trait _OtherTwo
  fun tag two(x: Any tag, y: Any tag)
  fun other()

class _Generic[B: Any #any]
  fun ref f[D: Any val, X: Any #any = (D | B)](d: D, x: X): X =>
    consume x

primitive _Dropped
  // Ponyc can't tell about `x`, but `y` definitely isn't safe.
  fun address(r: (_Two iso & _OtherTwo iso)) =>
    @sink(addressof r.two)

  // Ponyc can't tell whether the receiver can return the default of `X`.
  fun inferred[Q: (U8 | String)](
    r: _Generic[(_Grows[None] tag | _Item ref)] iso, q: Q)
  =>
    let z: (Q | U8) = r.f(q, iftype Q <: U8 then U8(1) else q end)

actor Main
  new create(env: Env) => None
