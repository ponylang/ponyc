trait C07T[A: Any val]
  be ping(o: OutStream) =>
    o.print("signature-behavior-group-overridden-by-non-actors: trait")
  be ping(o: OutStream) iftype A <: U8 =>
    o.print("signature-behavior-group-overridden-by-non-actors: trait8")

class C07C is C07T[U16]
  new create() => None
  fun tag ping(o: OutStream) =>
    o.print("signature-behavior-group-overridden-by-non-actors: class")

class C07D is C07T[U8]
  new create() => None
  fun tag ping(o: OutStream) =>
    o.print("signature-behavior-group-overridden-by-non-actors: class8")

actor C07Act is C07T[U8]
  new create() => None

trait C07Q is C07T[U16]
  fun tag ping(o: OutStream) =>
    o.print("signature-behavior-group-overridden-by-non-actors: middle")

primitive C07P is C07Q

struct C07S is C07T[U16]
  new create() => None
  fun tag ping(o: OutStream) =>
    o.print("signature-behavior-group-overridden-by-non-actors: struct")

trait C08T
  fun q[X]() => None
  fun k(): String =>
    this.>q[U8]()
    "k"

struct C08S is C08T
  new create() => None

trait C09T
  fun q[X](): String => "q"
  fun h(): String => "h"
  fun k(): String => this.>q[U8]().h()

struct C09S is C09T
  new create() => None

trait C10T
  fun n(): String => "t"

struct C10S is C10T
  new create() => None

trait C11T
  fun n(): String => "n"
  fun h(): String => "h"
  fun f(): String => this.n()
  fun k(): String => "g" + (this is this).string()
  fun c(): String => this.>n().h()
  fun sf(): String => (h(); this).n()
  fun sk(): String => "g" + ((h(); this) is (this)).string()
  fun sc(): String => (n(); (h(); this)).>n().h()

struct C11S is C11T
  new create() => None

trait C12T
  fun name(): String => "t"
  fun touch() => None
  fun call_name(): String => name()
  fun quiet(): String =>
    this.>touch()
    name()
  fun same(): Bool => this is this
  fun differs(): Bool => this isnt this
  fun hashed(): Bool => (digestof this) == (digestof this)
  fun same_in_parens(): Bool => (this) is this
  fun hashed_in_parens(): Bool => (digestof (this)) == (digestof this)
  fun hashed_chain(): Bool => (digestof this.>touch()) == (digestof this)

struct C12S is C12T
  new create() => None
  fun name(): String => "s"
