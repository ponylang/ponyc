// An iftype condition with a capability set and no type depends only on the
// capability of the type argument.

class Text

class \nosupertype\ Hidden

trait Named

class Name is Named

trait Titled
  fun title(): String => "title"

class Page is Titled
  let text: String ref
  let number: U32 = 7
  embed bytes: Array[U8] = [1; 2; 3]
  new create(text': String ref) => text = text'

class Cell[X: Any val]
  let value: X
  new create(value': X) => value = value'

// Fields of type parameters that an iftype narrows, or that have an
// intersection as their constraint.
primitive Fields
  fun both[A: (Page #read & Titled #read)](x: A): String =>
    x.text.clone() + x.number.string() + x.bytes.size().string() + x.title()

  fun narrowed[A: Page #any](x: A): String =>
    iftype A <: Page #read then "read " + x.text.clone() else "opaque" end

  // In the inner branch, X is a U8, and the constraint names Cell[X] and
  // Cell[U8]. The field is an X.
  fun of_two[X: Stringable val, A: Cell[X] #any](x: A): String =>
    iftype X <: U8 then
      iftype A <: Cell[U8] ref then
        let value: X = x.value
        (x.value + 1).string() + value.string()
      else
        "not ref"
      end
    else
      "not a U8"
    end

primitive Conditions
  fun read[A: #any*](): Bool =>
    iftype A <: #read then true else false end

  fun send[A: #any*](): Bool =>
    iftype A <: #send then true else false end

  fun send_star[A: #any*](): Bool =>
    iftype A <: #send* then true else false end

  fun share[A: #any*](): Bool =>
    iftype A <: #share then true else false end

  fun alias[A: #any*](): Bool =>
    iftype A <: #alias then true else false end

  fun any[A: #any*](): Bool =>
    iftype A <: #any then true else false end

  fun any_star[A: #any*](): Bool =>
    iftype A <: #any* then true else false end

  fun send_eph[A: #any*](): Bool =>
    iftype A <: #send^ then true else false end

  fun any_eph[A: #any*](): Bool =>
    iftype A <: #any^ then true else false end

  fun send_star_eph[A: #any*](): Bool =>
    iftype A <: #send*^ then true else false end

  fun any_star_eph[A: #any*](): Bool =>
    iftype A <: #any*^ then true else false end

  fun read_eph[A: #any*](): Bool =>
    iftype A <: #read^ then true else false end

  fun share_eph[A: #any*](): Bool =>
    iftype A <: #share^ then true else false end

  fun alias_eph[A: #any*](): Bool =>
    iftype A <: #alias^ then true else false end

  fun in_union[A: #any*](): Bool =>
    iftype A <: (Name ref | #share) then true else false end

  fun in_intersection[A: #any*](): Bool =>
    iftype A <: (Named #any* & #send) then true else false end

  fun in_union_eph[A: #any*](): Bool =>
    iftype A <: (Name ref | #send^) then true else false end

  fun in_intersection_eph[A: #any*](): Bool =>
    iftype A <: (Named #any* & #send^) then true else false end

  fun in_tuple[A: #any*, B: #any*](): Bool =>
    iftype (A, B) <: (#share, #send) then true else false end

  fun send_in_plain[A](): Bool =>
    iftype A <: #send then true else false end

  fun send_eph_in_plain[A](): Bool =>
    iftype A <: #send^ then true else false end

  fun any_in_any[A: #any](): Bool =>
    iftype A <: #any then true else false end

  fun send_in_iso[A: Text iso](): Bool =>
    iftype A <: #send then true else false end

  fun after[A](value: A): (A | None) =>
    let result = iftype A <: #share then consume value end
    consume result

  fun first_of[A: #any*](): String =>
    iftype A <: #share then "share"
    elseif A <: #send^ then "send^"
    elseif A <: #read then "read"
    elseif A <: #any* then "any*"
    else "none"
    end

// The set replaces the capability of the type argument, also if the alias's type
// parameter already has the same set as its constraint.
type Same[X: #any*] is X
type OfRead[X: #read] is X
type OfSend[X: #send] is X
type OfSendStar[X: #send*] is X

interface val Condition
  fun apply[A: Text #any*](): Bool

actor Main
  let _out: OutStream

  new create(env: Env) =>
    _out = env.out
    show("#read", [
      Conditions.read[Text iso^]()
      Conditions.read[Text iso]()
      Conditions.read[Text trn^]()
      Conditions.read[Text trn]()
      Conditions.read[Text ref]()
      Conditions.read[Text val]()
      Conditions.read[Text box]()
      Conditions.read[Text tag]()
    ])
    show("#send", [
      Conditions.send[Text iso^]()
      Conditions.send[Text iso]()
      Conditions.send[Text trn^]()
      Conditions.send[Text trn]()
      Conditions.send[Text ref]()
      Conditions.send[Text val]()
      Conditions.send[Text box]()
      Conditions.send[Text tag]()
    ])
    show("#send*", [
      Conditions.send_star[Text iso^]()
      Conditions.send_star[Text iso]()
      Conditions.send_star[Text trn^]()
      Conditions.send_star[Text trn]()
      Conditions.send_star[Text ref]()
      Conditions.send_star[Text val]()
      Conditions.send_star[Text box]()
      Conditions.send_star[Text tag]()
    ])
    show("#share", [
      Conditions.share[Text iso^]()
      Conditions.share[Text iso]()
      Conditions.share[Text trn^]()
      Conditions.share[Text trn]()
      Conditions.share[Text ref]()
      Conditions.share[Text val]()
      Conditions.share[Text box]()
      Conditions.share[Text tag]()
    ])
    show("#alias", [
      Conditions.alias[Text iso^]()
      Conditions.alias[Text iso]()
      Conditions.alias[Text trn^]()
      Conditions.alias[Text trn]()
      Conditions.alias[Text ref]()
      Conditions.alias[Text val]()
      Conditions.alias[Text box]()
      Conditions.alias[Text tag]()
    ])
    show("#any", [
      Conditions.any[Text iso^]()
      Conditions.any[Text iso]()
      Conditions.any[Text trn^]()
      Conditions.any[Text trn]()
      Conditions.any[Text ref]()
      Conditions.any[Text val]()
      Conditions.any[Text box]()
      Conditions.any[Text tag]()
    ])
    show("#any*", [
      Conditions.any_star[Text iso^]()
      Conditions.any_star[Text iso]()
      Conditions.any_star[Text trn^]()
      Conditions.any_star[Text trn]()
      Conditions.any_star[Text ref]()
      Conditions.any_star[Text val]()
      Conditions.any_star[Text box]()
      Conditions.any_star[Text tag]()
    ])
    show("#send^", [
      Conditions.send_eph[Text iso^]()
      Conditions.send_eph[Text iso]()
      Conditions.send_eph[Text trn^]()
      Conditions.send_eph[Text trn]()
      Conditions.send_eph[Text ref]()
      Conditions.send_eph[Text val]()
      Conditions.send_eph[Text box]()
      Conditions.send_eph[Text tag]()
    ])
    show("#any^", [
      Conditions.any_eph[Text iso^]()
      Conditions.any_eph[Text iso]()
      Conditions.any_eph[Text trn^]()
      Conditions.any_eph[Text trn]()
      Conditions.any_eph[Text ref]()
      Conditions.any_eph[Text val]()
      Conditions.any_eph[Text box]()
      Conditions.any_eph[Text tag]()
    ])
    show("#send*^", [
      Conditions.send_star_eph[Text iso^]()
      Conditions.send_star_eph[Text iso]()
      Conditions.send_star_eph[Text trn^]()
      Conditions.send_star_eph[Text trn]()
      Conditions.send_star_eph[Text ref]()
      Conditions.send_star_eph[Text val]()
      Conditions.send_star_eph[Text box]()
      Conditions.send_star_eph[Text tag]()
    ])
    show("#any*^", [
      Conditions.any_star_eph[Text iso^]()
      Conditions.any_star_eph[Text iso]()
      Conditions.any_star_eph[Text trn^]()
      Conditions.any_star_eph[Text trn]()
      Conditions.any_star_eph[Text ref]()
      Conditions.any_star_eph[Text val]()
      Conditions.any_star_eph[Text box]()
      Conditions.any_star_eph[Text tag]()
    ])
    show("#read^", [
      Conditions.read_eph[Text iso^]()
      Conditions.read_eph[Text iso]()
      Conditions.read_eph[Text trn^]()
      Conditions.read_eph[Text trn]()
      Conditions.read_eph[Text ref]()
      Conditions.read_eph[Text val]()
      Conditions.read_eph[Text box]()
      Conditions.read_eph[Text tag]()
    ])
    show("#share^", [
      Conditions.share_eph[Text iso^]()
      Conditions.share_eph[Text iso]()
      Conditions.share_eph[Text trn^]()
      Conditions.share_eph[Text trn]()
      Conditions.share_eph[Text ref]()
      Conditions.share_eph[Text val]()
      Conditions.share_eph[Text box]()
      Conditions.share_eph[Text tag]()
    ])
    show("#alias^", [
      Conditions.alias_eph[Text iso^]()
      Conditions.alias_eph[Text iso]()
      Conditions.alias_eph[Text trn^]()
      Conditions.alias_eph[Text trn]()
      Conditions.alias_eph[Text ref]()
      Conditions.alias_eph[Text val]()
      Conditions.alias_eph[Text box]()
      Conditions.alias_eph[Text tag]()
    ])
    show("hidden #send", [
      Conditions.send[Hidden iso^]()
      Conditions.send[Hidden iso]()
      Conditions.send[Hidden trn^]()
      Conditions.send[Hidden trn]()
      Conditions.send[Hidden ref]()
      Conditions.send[Hidden val]()
      Conditions.send[Hidden box]()
      Conditions.send[Hidden tag]()
    ])
    show("hidden #any*", [
      Conditions.any_star[Hidden iso^]()
      Conditions.any_star[Hidden iso]()
      Conditions.any_star[Hidden trn^]()
      Conditions.any_star[Hidden trn]()
      Conditions.any_star[Hidden ref]()
      Conditions.any_star[Hidden val]()
      Conditions.any_star[Hidden box]()
      Conditions.any_star[Hidden tag]()
    ])
    show("hidden #any^", [
      Conditions.any_eph[Hidden iso^]()
      Conditions.any_eph[Hidden iso]()
      Conditions.any_eph[Hidden trn^]()
      Conditions.any_eph[Hidden trn]()
      Conditions.any_eph[Hidden ref]()
      Conditions.any_eph[Hidden val]()
      Conditions.any_eph[Hidden box]()
      Conditions.any_eph[Hidden tag]()
    ])
    show("union Name", [
      Conditions.in_union[Name iso^]()
      Conditions.in_union[Name iso]()
      Conditions.in_union[Name trn^]()
      Conditions.in_union[Name trn]()
      Conditions.in_union[Name ref]()
      Conditions.in_union[Name val]()
      Conditions.in_union[Name box]()
      Conditions.in_union[Name tag]()
    ])
    show("union Text", [
      Conditions.in_union[Text iso^]()
      Conditions.in_union[Text iso]()
      Conditions.in_union[Text trn^]()
      Conditions.in_union[Text trn]()
      Conditions.in_union[Text ref]()
      Conditions.in_union[Text val]()
      Conditions.in_union[Text box]()
      Conditions.in_union[Text tag]()
    ])
    show("intersection Name", [
      Conditions.in_intersection[Name iso^]()
      Conditions.in_intersection[Name iso]()
      Conditions.in_intersection[Name trn^]()
      Conditions.in_intersection[Name trn]()
      Conditions.in_intersection[Name ref]()
      Conditions.in_intersection[Name val]()
      Conditions.in_intersection[Name box]()
      Conditions.in_intersection[Name tag]()
    ])
    show("intersection Text", [
      Conditions.in_intersection[Text iso^]()
      Conditions.in_intersection[Text iso]()
      Conditions.in_intersection[Text trn^]()
      Conditions.in_intersection[Text trn]()
      Conditions.in_intersection[Text ref]()
      Conditions.in_intersection[Text val]()
      Conditions.in_intersection[Text box]()
      Conditions.in_intersection[Text tag]()
    ])
    show("union ^ Name", [
      Conditions.in_union_eph[Name iso^]()
      Conditions.in_union_eph[Name iso]()
      Conditions.in_union_eph[Name trn^]()
      Conditions.in_union_eph[Name trn]()
      Conditions.in_union_eph[Name ref]()
      Conditions.in_union_eph[Name val]()
      Conditions.in_union_eph[Name box]()
      Conditions.in_union_eph[Name tag]()
    ])
    show("union ^ Text", [
      Conditions.in_union_eph[Text iso^]()
      Conditions.in_union_eph[Text iso]()
      Conditions.in_union_eph[Text trn^]()
      Conditions.in_union_eph[Text trn]()
      Conditions.in_union_eph[Text ref]()
      Conditions.in_union_eph[Text val]()
      Conditions.in_union_eph[Text box]()
      Conditions.in_union_eph[Text tag]()
    ])
    show("intersection ^ Name", [
      Conditions.in_intersection_eph[Name iso^]()
      Conditions.in_intersection_eph[Name iso]()
      Conditions.in_intersection_eph[Name trn^]()
      Conditions.in_intersection_eph[Name trn]()
      Conditions.in_intersection_eph[Name ref]()
      Conditions.in_intersection_eph[Name val]()
      Conditions.in_intersection_eph[Name box]()
      Conditions.in_intersection_eph[Name tag]()
    ])
    show("intersection ^ Text", [
      Conditions.in_intersection_eph[Text iso^]()
      Conditions.in_intersection_eph[Text iso]()
      Conditions.in_intersection_eph[Text trn^]()
      Conditions.in_intersection_eph[Text trn]()
      Conditions.in_intersection_eph[Text ref]()
      Conditions.in_intersection_eph[Text val]()
      Conditions.in_intersection_eph[Text box]()
      Conditions.in_intersection_eph[Text tag]()
    ])
    // An `[A]` or an `[A: #any]` can't be an `iso^` or a `trn^`.
    show("[A] #send", [
      false
      Conditions.send_in_plain[Text iso]()
      false
      Conditions.send_in_plain[Text trn]()
      Conditions.send_in_plain[Text ref]()
      Conditions.send_in_plain[Text val]()
      Conditions.send_in_plain[Text box]()
      Conditions.send_in_plain[Text tag]()
    ])
    show("[A] #send^", [
      false
      Conditions.send_eph_in_plain[Text iso]()
      false
      Conditions.send_eph_in_plain[Text trn]()
      Conditions.send_eph_in_plain[Text ref]()
      Conditions.send_eph_in_plain[Text val]()
      Conditions.send_eph_in_plain[Text box]()
      Conditions.send_eph_in_plain[Text tag]()
    ])
    show("[A: #any] #any", [
      false
      Conditions.any_in_any[Text iso]()
      false
      Conditions.any_in_any[Text trn]()
      Conditions.any_in_any[Text ref]()
      Conditions.any_in_any[Text val]()
      Conditions.any_in_any[Text box]()
      Conditions.any_in_any[Text tag]()
    ])

    line("[A: Text iso] #send iso", Conditions.send_in_iso[Text iso]())

    line("tuple", Conditions.in_tuple[Text val, Text iso]())
    line("tuple first", Conditions.in_tuple[Text iso, Text iso]())
    line("tuple second", Conditions.in_tuple[Text val, Text ref]())
    line("tuple argument", Conditions.share[(Text val, Hidden tag)]())
    line("tuple argument element", Conditions.share[(Text val, Hidden ref)]())

    _out.print("first of iso^: " + Conditions.first_of[Text iso^]())
    _out.print("first of iso: " + Conditions.first_of[Text iso]())
    _out.print("first of trn^: " + Conditions.first_of[Text trn^]())
    _out.print("first of trn: " + Conditions.first_of[Text trn]())
    _out.print("first of ref: " + Conditions.first_of[Text ref]())
    _out.print("first of val: " + Conditions.first_of[Text val]())
    _out.print("first of box: " + Conditions.first_of[Text box]())
    _out.print("first of tag: " + Conditions.first_of[Text tag]())

    line("after U64", Conditions.after[U64](7) is U64(7))
    line("after tuple",
      match Conditions.after[(U8, String)]((1, "one"))
      | (let n: U8, let s: String) => (n == 1) and (s == "one")
      | None => false
      end)
    line("after ref", Conditions.after[Text ref](Text) is None)

    let page = Page("page".clone())
    _out.print("both ref: " + Fields.both[Page ref](page))
    _out.print("both val: " + Fields.both[Page val](
      recover Page("val".clone()) end))
    _out.print("narrowed ref: " + Fields.narrowed[Page ref](page))
    _out.print("narrowed tag: " + Fields.narrowed[Page tag](page))
    _out.print("of two ref: " + Fields.of_two[U8, Cell[U8] ref](Cell[U8](8)))
    _out.print("of two box: " + Fields.of_two[U8, Cell[U8] box](Cell[U8](8)))
    _out.print("of two strings: " +
      Fields.of_two[String, Cell[String] ref](Cell[String]("x")))
    aliases()

  // Prints the capabilities for which a condition is true.
  fun show(name: String, results: Array[Bool]) =>
    let caps = [
      "iso^"; "iso"; "trn^"; "trn"; "ref"; "val"; "box"; "tag"
    ]
    let held = Array[String]
    for (i, cap) in caps.pairs() do
      if try results(i)? else false end then held.push(cap) end
    end
    if held.size() == 0 then held.push("none") end
    _out.print(name + ": " + " ".join(held.values()))

  fun line(name: String, result: Bool) =>
    _out.print(name + ": " + result.string())

  fun aliases() =>
    show_condition("OfRead[val] #read", {[A: Text #any*](): Bool =>
      iftype A <: OfRead[Text val] #read then true else false end })
    show_condition("OfSend[val] #send", {[A: Text #any*](): Bool =>
      iftype A <: OfSend[Text val] #send then true else false end })
    show_condition("OfSend[val] #send^", {[A: Text #any*](): Bool =>
      iftype A <: OfSend[Text val] #send^ then true else false end })
    show_condition("OfSendStar[val] #send*", {[A: Text #any*](): Bool =>
      iftype A <: OfSendStar[Text val] #send* then true else false end })
    show_condition("Same #send*^", {[A: Text #any*](): Bool =>
      iftype A <: Same[Text] #send*^ then true else false end })
    show_condition("Same #any*", {[A: Text #any*](): Bool =>
      iftype A <: Same[Text] #any* then true else false end })

  fun show_condition(name: String, condition: Condition) =>
    show(name, [
      condition[Text iso^]()
      condition[Text iso]()
      condition[Text trn^]()
      condition[Text trn]()
      condition[Text ref]()
      condition[Text val]()
      condition[Text box]()
      condition[Text tag]()
    ])
