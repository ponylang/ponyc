// One member of the union is a type parameter. The type argument that replaces
// it has to keep the capability that the call gives `this`.

class val Holder[A]
  new val create() => None

primitive Show
  fun apply(x: Any val): String =>
    match x
    | let _: Holder[String ref] => "ref"
    | let _: Holder[String val] => "val"
    | let _: Holder[String box] => "box"
    else
      "other"
    end

interface HasLook[T: Any #any]
  fun box look(): (Holder[this->T] | None)

class E[T: Any #any]
  new create() => None
  fun box look(): (Holder[this->T] | None) => Holder[this->T]

class F[T: Any #any]
  new create() => None
  fun box look(): (Holder[this->T] | None) => Holder[this->T]

// Each primitive's name has the capability of the type parameter and then that
// of F. The matches are exhaustive, so the last case runs for any object that
// isn't the `Holder`. The output lines `read_ref`, `read_val` and `read_box`
// are `ReadBox` with a `ref`, `val` and `box` type argument.
primitive IsoVal[T: Any #any, A: HasLook[T] iso]
  fun first(x: (A | F[T] val)): String =>
    match \exhaustive\ (consume x).look()
    | let h: Holder[box->T] => Show(h)
    | None => "none"
    end

  fun last(x: (F[T] val | A)): String =>
    match \exhaustive\ (consume x).look()
    | let h: Holder[box->T] => Show(h)
    | None => "none"
    end

primitive TrnVal[T: Any #any, A: HasLook[T] trn]
  fun first(x: (A | F[T] val)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[box->T] => Show(h)
    | None => "none"
    end

  fun last(x: (F[T] val | A)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[box->T] => Show(h)
    | None => "none"
    end

primitive RefVal[T: Any #any, A: HasLook[T] ref]
  fun first(x: (A | F[T] val)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[box->T] => Show(h)
    | None => "none"
    end

  fun last(x: (F[T] val | A)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[box->T] => Show(h)
    | None => "none"
    end

primitive RefBox[T: Any #any, A: HasLook[T] ref]
  fun first(x: (A | F[T] box)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[box->T] => Show(h)
    | None => "none"
    end

  fun last(x: (F[T] box | A)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[box->T] => Show(h)
    | None => "none"
    end

primitive ValRef[T: Any #any, A: HasLook[T] val]
  fun first(x: (A | F[T] ref)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[box->T] => Show(h)
    | None => "none"
    end

  fun last(x: (F[T] ref | A)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[box->T] => Show(h)
    | None => "none"
    end

primitive ValBox[T: Any #any, A: HasLook[T] val]
  fun first(x: (A | F[T] box)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[box->T] => Show(h)
    | None => "none"
    end

  fun last(x: (F[T] box | A)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[box->T] => Show(h)
    | None => "none"
    end

primitive BoxRef[T: Any #any, A: HasLook[T] box]
  fun first(x: (A | F[T] ref)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[box->T] => Show(h)
    | None => "none"
    end

  fun last(x: (F[T] ref | A)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[box->T] => Show(h)
    | None => "none"
    end

primitive TrnRef[T: Any #any, A: HasLook[T] trn]
  fun first(x: (A | F[T] ref)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[ref->T] => Show(h)
    | None => "none"
    end

  fun last(x: (F[T] ref | A)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[ref->T] => Show(h)
    | None => "none"
    end

primitive RefTrn[T: Any #any, A: HasLook[T] ref]
  fun first(x: (A | F[T] trn)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[ref->T] => Show(h)
    | None => "none"
    end

  fun last(x: (F[T] trn | A)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[ref->T] => Show(h)
    | None => "none"
    end

primitive ValVal[T: Any #any, A: HasLook[T] val]
  fun first(x: (A | F[T] val)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[val->T] => Show(h)
    | None => "none"
    end

  fun last(x: (F[T] val | A)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[val->T] => Show(h)
    | None => "none"
    end

primitive ReadBox[T: Any #any, A: HasLook[T] #read]
  fun first(x: (A | F[T] box)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[box->T] => Show(h)
    | None => "none"
    end

  fun last(x: (F[T] box | A)): String =>
    match \exhaustive\ x.look()
    | let h: Holder[box->T] => Show(h)
    | None => "none"
    end

actor Main
  new create(env: Env) =>
    let iso_val = IsoVal[String ref, E[String ref] iso]
    env.out.print("iso_val " +
      iso_val.first(recover iso E[String ref] end) + " " +
      iso_val.first(recover val F[String ref] end) + " " +
      iso_val.last(recover iso E[String ref] end) + " " +
      iso_val.last(recover val F[String ref] end))
    let trn_val = TrnVal[String ref, E[String ref] trn]
    env.out.print("trn_val " +
      trn_val.first(recover trn E[String ref] end) + " " +
      trn_val.first(recover val F[String ref] end) + " " +
      trn_val.last(recover trn E[String ref] end) + " " +
      trn_val.last(recover val F[String ref] end))
    let ref_val = RefVal[String ref, E[String ref] ref]
    env.out.print("ref_val " +
      ref_val.first(E[String ref]) + " " +
      ref_val.first(recover val F[String ref] end) + " " +
      ref_val.last(E[String ref]) + " " +
      ref_val.last(recover val F[String ref] end))
    let ref_box = RefBox[String ref, E[String ref] ref]
    env.out.print("ref_box " +
      ref_box.first(E[String ref]) + " " +
      ref_box.first(recover box F[String ref] end) + " " +
      ref_box.last(E[String ref]) + " " +
      ref_box.last(recover box F[String ref] end))
    let val_ref = ValRef[String ref, E[String ref] val]
    env.out.print("val_ref " +
      val_ref.first(recover val E[String ref] end) + " " +
      val_ref.first(F[String ref]) + " " +
      val_ref.last(recover val E[String ref] end) + " " +
      val_ref.last(F[String ref]))
    let val_box = ValBox[String ref, E[String ref] val]
    env.out.print("val_box " +
      val_box.first(recover val E[String ref] end) + " " +
      val_box.first(recover box F[String ref] end) + " " +
      val_box.last(recover val E[String ref] end) + " " +
      val_box.last(recover box F[String ref] end))
    let box_ref = BoxRef[String ref, E[String ref] box]
    env.out.print("box_ref " +
      box_ref.first(recover box E[String ref] end) + " " +
      box_ref.first(F[String ref]) + " " +
      box_ref.last(recover box E[String ref] end) + " " +
      box_ref.last(F[String ref]))
    let trn_ref = TrnRef[String ref, E[String ref] trn]
    env.out.print("trn_ref " +
      trn_ref.first(recover trn E[String ref] end) + " " +
      trn_ref.first(F[String ref]) + " " +
      trn_ref.last(recover trn E[String ref] end) + " " +
      trn_ref.last(F[String ref]))
    let ref_trn = RefTrn[String ref, E[String ref] ref]
    env.out.print("ref_trn " +
      ref_trn.first(E[String ref]) + " " +
      ref_trn.first(recover trn F[String ref] end) + " " +
      ref_trn.last(E[String ref]) + " " +
      ref_trn.last(recover trn F[String ref] end))
    let val_val = ValVal[String ref, E[String ref] val]
    env.out.print("val_val " +
      val_val.first(recover val E[String ref] end) + " " +
      val_val.first(recover val F[String ref] end) + " " +
      val_val.last(recover val E[String ref] end) + " " +
      val_val.last(recover val F[String ref] end))
    let read_ref = ReadBox[String ref, E[String ref] ref]
    env.out.print("read_ref " +
      read_ref.first(E[String ref]) + " " +
      read_ref.first(recover box F[String ref] end) + " " +
      read_ref.last(E[String ref]) + " " +
      read_ref.last(recover box F[String ref] end))
    let read_val = ReadBox[String ref, E[String ref] val]
    env.out.print("read_val " +
      read_val.first(recover val E[String ref] end) + " " +
      read_val.first(recover box F[String ref] end) + " " +
      read_val.last(recover val E[String ref] end) + " " +
      read_val.last(recover box F[String ref] end))
    let read_box = ReadBox[String ref, E[String ref] box]
    env.out.print("read_box " +
      read_box.first(recover box E[String ref] end) + " " +
      read_box.first(recover box F[String ref] end) + " " +
      read_box.last(recover box E[String ref] end) + " " +
      read_box.last(recover box F[String ref] end))
