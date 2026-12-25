// `this` has one capability in the methods that a call on a union can run. The
// type checker uses it for the type of the result, and the program has to run
// the method with the same one.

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

class C
  new create() => None
  fun box st(): Holder[this->String ref] => Holder[this->String ref]

class D
  new create() => None
  fun box st(): Holder[this->String ref] => Holder[this->String ref]

// Each result type allows only the version of the method that has to run.
primitive Pairs
  fun iso_iso(x: (C iso | D iso)): Holder[String ref] => x.st()
  fun iso_trn(x: (C iso | D trn)): Holder[String ref] => x.st()
  fun iso_ref(x: (C iso | D ref)): Holder[String ref] => x.st()
  fun iso_val(x: (C iso | D val)): Holder[String box] => x.st()
  fun iso_box(x: (C iso | D box)): Holder[String box] => (consume x).st()
  fun trn_trn(x: (C trn | D trn)): Holder[String ref] => x.st()
  fun trn_ref(x: (C trn | D ref)): Holder[String ref] => x.st()
  fun trn_val(x: (C trn | D val)): Holder[String box] => x.st()
  fun trn_box(x: (C trn | D box)): Holder[String box] => x.st()
  fun ref_ref(x: (C ref | D ref)): Holder[String ref] => x.st()
  fun ref_val(x: (C ref | D val)): Holder[String box] => x.st()
  fun ref_box(x: (C ref | D box)): Holder[String box] => x.st()
  fun val_val(x: (C val | D val)): Holder[String val] => x.st()
  fun val_box(x: (C val | D box)): Holder[String box] => x.st()
  fun box_box(x: (C box | D box)): Holder[String box] => x.st()

// The types in a `fun box` can depend on the capability of `this`. Which
// version of C1's method runs depends on the union, whatever kind of method the
// other member has.
class C1
  new create() => None
  fun box m(): Any val => Holder[this->String ref]

class C2Ref
  new create() => None
  fun ref m(): Any val => "C2"

class C2Val
  new create() => None
  fun val m(): Any val => "C2"

class C2Tag
  new create() => None
  fun tag m(): Any val => "C2"

actor A2
  be m() => None

primitive C2Primitive
  fun box m(): Any val => Holder[this->String ref]

primitive Kinds
  fun ref_ref(x: (C1 ref | C2Ref ref)): Any val => x.m()
  fun trn_ref(x: (C1 trn | C2Ref ref)): Any val => x.m()
  fun iso_val(x: (C1 iso | C2Val iso)): Any val => (consume x).m()
  fun val_val(x: (C2Val val | C1 val)): Any val => x.m()
  fun ref_tag(x: (C1 ref | C2Tag ref)): Any val => x.m()
  fun mixed_tag(x: (C2Tag ref | C1 val)): Any val => x.m()
  fun val_tag(x: (C1 val | C2Tag val)): Any val => x.m()
  fun val_primitive(x: (C1 val | C2Primitive)): Any val => x.m()
  fun ref_primitive(x: (C1 ref | C2Primitive)): Any val => x.m()
  fun ref_actor(x: (C1 ref | A2 ref)): (Any val | None) => x.m()

// The match is exhaustive, so its last case runs for any object that isn't a
// `Holder[String ref]`.
primitive Branch
  fun fetch(x: (C ref | D trn)): (Holder[String ref] | None) => x.st()

  fun apply(x: (C ref | D trn)): String =>
    match \exhaustive\ fetch(consume x)
    | let _: Holder[String ref] => "holder"
    | None => "none"
    end

// The type argument for a type parameter can be a union too. The call is
// checked with the type parameter as `this`, and the method that runs has one
// capability for the whole union.
interface ValM
  fun val m(): Any val

primitive TypeArgument
  fun st[A: (C ref | D trn)](x: A): Any val => (consume x).st()
  fun val_m[A: ValM iso](x: A): Any val => (consume x).m()

actor Main
  new create(env: Env) =>
    env.out.print("iso iso " + Show(Pairs.iso_iso(recover iso C end)) + " " +
      Show(Pairs.iso_iso(recover iso D end)))
    env.out.print("iso trn " + Show(Pairs.iso_trn(recover iso C end)) + " " +
      Show(Pairs.iso_trn(recover trn D end)))
    env.out.print("iso ref " + Show(Pairs.iso_ref(recover iso C end)) + " " +
      Show(Pairs.iso_ref(D)))
    env.out.print("iso val " + Show(Pairs.iso_val(recover iso C end)) + " " +
      Show(Pairs.iso_val(recover val D end)))
    env.out.print("iso box " + Show(Pairs.iso_box(recover iso C end)) + " " +
      Show(Pairs.iso_box(recover box D end)))
    env.out.print("trn trn " + Show(Pairs.trn_trn(recover trn C end)) + " " +
      Show(Pairs.trn_trn(recover trn D end)))
    env.out.print("trn ref " + Show(Pairs.trn_ref(recover trn C end)) + " " +
      Show(Pairs.trn_ref(D)))
    env.out.print("trn val " + Show(Pairs.trn_val(recover trn C end)) + " " +
      Show(Pairs.trn_val(recover val D end)))
    env.out.print("trn box " + Show(Pairs.trn_box(recover trn C end)) + " " +
      Show(Pairs.trn_box(recover box D end)))
    env.out.print("ref ref " + Show(Pairs.ref_ref(C)) + " " +
      Show(Pairs.ref_ref(D)))
    env.out.print("ref val " + Show(Pairs.ref_val(C)) + " " +
      Show(Pairs.ref_val(recover val D end)))
    env.out.print("ref box " + Show(Pairs.ref_box(C)) + " " +
      Show(Pairs.ref_box(recover box D end)))
    env.out.print("val val " + Show(Pairs.val_val(recover val C end)) + " " +
      Show(Pairs.val_val(recover val D end)))
    env.out.print("val box " + Show(Pairs.val_box(recover val C end)) + " " +
      Show(Pairs.val_box(recover box D end)))
    env.out.print("box box " + Show(Pairs.box_box(recover box C end)) + " " +
      Show(Pairs.box_box(recover box D end)))
    env.out.print("ref_ref " + Show(Kinds.ref_ref(C1)))
    env.out.print("trn_ref " + Show(Kinds.trn_ref(recover trn C1 end)))
    env.out.print("iso_val " + Show(Kinds.iso_val(recover iso C1 end)))
    env.out.print("val_val " + Show(Kinds.val_val(recover val C1 end)))
    env.out.print("ref_tag " + Show(Kinds.ref_tag(C1)))
    env.out.print("mixed_tag " + Show(Kinds.mixed_tag(recover val C1 end)))
    env.out.print("val_tag " + Show(Kinds.val_tag(recover val C1 end)))
    env.out.print("val_primitive " +
      Show(Kinds.val_primitive(recover val C1 end)) + " " +
      Show(Kinds.val_primitive(C2Primitive)))
    env.out.print("ref_primitive " + Show(Kinds.ref_primitive(C1)) + " " +
      Show(Kinds.ref_primitive(C2Primitive)))
    env.out.print("ref_actor " +
      match Kinds.ref_actor(C1)
      | let x: Any val => Show(x)
      end)
    env.out.print("others " +
      match Kinds.iso_val(recover iso C2Val end)
      | let s: String => s
      else
        "other"
      end)
    env.out.print("branch " + Branch(C) + " " + Branch(recover trn D end))
    env.out.print("type argument " +
      Show(TypeArgument.st[(C ref | D trn)](C)) + " " +
      Show(TypeArgument.st[(C ref | D trn)](recover trn D end)))
    env.out.print("type argument val " +
      Show(TypeArgument.val_m[(C1 iso | C2Val iso)](recover iso C1 end)) + " " +
      Show(TypeArgument.val_m[(C2Val iso | C1 iso)](recover iso C1 end)) + " " +
      Show(TypeArgument.val_m[C1 iso](recover iso C1 end)))
