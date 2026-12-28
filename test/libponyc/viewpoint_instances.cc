#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"

#include <string>

// Programs that depend on a viewpoint being compared for each capability that a
// type parameter or `this` in it can have. One bound for all of them can be
// missing, or can be a type that none of them gives.
class ViewpointInstancesTest : public PassTest
{
protected:
  std::string program(const char* method)
  {
    return std::string(
      "class C is Tr\n"
      "  var n: U8 = 0\n"
      "  fun tag id() => None\n"
      "  fun ref change(): U8 => 0\n"
      "class D\n"
      "  let c: C ref = C\n"
      "  fun box view(): this->C ref => c\n"
      "  fun box pair(): (this->C ref, this->C ref) => (c, c)\n"
      "  fun box each(f: {(this->C ref)}) => f(c)\n"
      "class F\n"
      "  let d: D ref = D\n"
      "class H[X: Any #any]\n"
      "class Same[X, Y: X]\n"
      "class Shared[X: C #share]\n"
      "interface VB[X: (C val | C box)]\n"
      "  fun box give(): X\n"
      "type AndAny[X: Any #any] is (X & Any val)\n"
      "type VBAndAny[X: (C val | C box)] is (VB[X] val & Any val)\n"
      "class Cell[T: C #any]\n"
      "  var x: T\n"
      "  new create(x': T) => x = consume x'\n"
      "type Id[X: Any #any*] is X\n"
      "class G[X]\n"
      "trait Tr\n"
      "interface Src[X: Any #any*]\n"
      "  fun box take(): X\n"
      "class P\n"
      "  ") + method + "\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
  }
};

TEST_F(ViewpointInstancesTest, Accepted)
{
  const char* methods[] = {
    // this->C trn is a trn, a val or a box.
    "fun box f(s: C iso): this->C trn => consume s",
    "fun box f[A: C trn](s: A): this->A => consume s",
    "fun box f[U: D val](s: C val): U->this->C trn => s",
    "fun box f[W: D #read](s: C iso): W->C trn => consume s",
    "fun box f[T: C #any](s: Cell[T] iso): this->T => (consume s).x",
    "fun box f[T: C #any](s: Cell[T] trn): this->T => (consume s).x",

    // iso->A is a C iso for each capability that A can have.
    "fun f[A: (C trn | C ref)](s: iso->A): A => consume s",
    "fun f[A: (C trn | C ref)](s: iso->A) =>\n"
    "    match consume s | let y: A => None end",
    "fun f[A: (C trn | C ref)](s: (iso->A | None)) =>\n"
    "    match consume s | let y: C iso => None end",

    // V can't be a ref, and iso->B is an iso or a val.
    "fun f[V: D #read](s: C val): (V->C ref | None) =>\n"
    "    iftype V <: (D val | D box) then s end",
    "fun f[B: (D ref | D val)](s: iso->B) => s.view()",
    "fun f[V: C #read](s: V->D iso) =>\n"
    "    iftype V <: (C ref | C val) then s.view() end",

    // Each capability that A can have fits the pattern.
    "fun f[A: (C iso | None)](s: A) =>\n"
    "    match consume s | let y: A box => None end",
    "fun f[A: C #any](s: A) =>\n"
    "    iftype A <: (C iso | C box) then\n"
    "      match consume s | let y: A box => None end\n"
    "    end",

    // `this` is a D ref in d.view, for a D iso and for a D trn.
    "fun f[A: (D iso | D trn)](d: A): C ref => (consume d).view()",
    "fun f[A: (D trn | D val)](d: A): C box => (consume d).view()",
    "fun f[A: D #any](d: A): (C ref | None) =>\n"
    "    iftype A <: (D iso | D trn) then (consume d).view() end",
    "fun f[A: (D iso | D trn)](d: A): A => (consume d) .> view()",
    "fun f[A: (D iso | D trn)](d: A, g: {(C ref)}) =>\n"
    "    (consume d).each(g)",

    "fun f[A: C #send](s: A) =>\n"
    "    iftype A <: C tag then match s | let y: A => None end end",
    "fun f[A: (C #send & (C tag | C val))](s: A) =>\n"
    "    match s | let y: A => None end",

    "fun f[W: D #any](z: C tag) =>\n"
    "    iftype W <: (D ref | D box) then let x: Id[W->C iso]! = z end",

    // An iftype leaves only ref for the left side of the viewpoint.
    "fun f[W: D #read](x: W->C ref) =>\n"
    "    iftype W <: (D ref | D tag) then let y: C ref = x end",
    "fun f[W: D #read](x: W->C ref) =>\n"
    "    iftype W <: (D val | D tag) then let y: C val = x end",
    "fun f[W: D #read](d: W): (C ref | None) =>\n"
    "    iftype W <: (D ref | D tag) then d.c end",
    "fun f[W: D #read](d: W): (None | U8) =>\n"
    "    iftype W <: (D ref | D tag) then d.c.change() end",

    // A `box` method on a consumed viewpoint has a ref as `this`.
    "fun f[A: (D iso | D trn)](d: ref->A): (C ref, C ref) =>\n"
    "    (consume d).pair()",
    "fun f[A: (D iso | D trn)](d: iso->A): (C ref, C ref) =>\n"
    "    (consume d).pair()",
    "fun f[A: (D iso | D trn)](d: Id[trn->A]): (C ref, C ref) =>\n"
    "    (consume d).pair()",

    // A `box` method on a field of a consumed value has a ref as `this`.
    "fun f[A: (F #any & (F iso | F trn))](x: A): (C ref, C ref) =>\n"
    "    (consume x).d.pair()",

    // An `as` with an A that can't be an iso needs no ephemeral value.
    "fun f[A: C #send](s: (ref->A | None)): (C tag | None) =>\n"
    "    iftype A <: C tag then try s as ref->A^ else None end else None end",
    "fun f[A: (C #send & (C tag | C val))](s: (A | None)): (A | None) =>\n"
    "    try s as A^ else None end",
    "fun f[A: C #send](s: (A | None)): (C tag | None) =>\n"
    "    iftype A <: C tag then try s as A^ else None end else None end",

    // An iftype or a constraint leaves no tag for the left side.
    "fun f[A: C #any](a: A): U8 =>\n"
    "    iftype A <: (C trn | C ref) then a.n else 0 end",
    "fun f[A: C #any](a: A): U8 =>\n"
    "    iftype A <: (C iso | C ref) then a.n else 0 end",
    "fun f[A: (C #any & (C trn | C ref))](a: A): U8 => a.n",
    "fun f[A: D #any](a: ref->A): U8 =>\n"
    "    iftype A <: (D trn | D ref) then a.c.n else 0 end",
    "fun f[A: D #any]() =>\n"
    "    iftype A <: (D trn | D ref) then\n"
    "      let y: A->C val = recover C end\n"
    "      let z: C val = recover val y end\n"
    "    end",
    "fun f[A: D #any](a: box->A!) =>\n"
    "    iftype A <: (D trn | D ref) then a.view() end",

    // An iftype leaves iso and ref, so a C ref can always be read through A.
    "fun f[A: D #any](d: D box) =>\n"
    "    iftype A <: (D iso | D ref) then\n"
    "      let y: (A->C ref | None) = None\n"
    "      match y\n"
    "      | None => None\n"
    "      else try (y as A->C ref).id() end\n"
    "      end\n"
    "    end",

    // An iftype leaves only tag, which stays a tag through any viewpoint.
    "fun f[T: D iso, A: Any #alias](s: val->A): (T^->A | None) =>\n"
    "    iftype A <: String tag then consume s else None end",

    // An iftype leaves only ref.
    "fun f[A: C #read](s: C ref) =>\n"
    "    iftype A <: (C ref | C tag) then let y: A = s end",
    "fun f[A: C #read]() =>\n"
    "    iftype A <: (C ref | C tag) then Same[A, C ref] end",

    // A capture of an A that can't be an iso needs no ephemeral value.
    "fun f[A: C #send](s: ref->A) =>\n"
    "    iftype A <: C tag then\n"
    "      match s | let y: A => None end\n"
    "    end",

    // A local can copy a viewpoint that is never an iso^ or a trn^.
    "fun f[T: D iso, A: C #any](s: Src[T^->A] box) =>\n"
    "    iftype A <: (C box | C tag) then let y: C tag = s.take() end",
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    DO(test_compile(program(method).c_str(), "expr"));
  }
}

TEST_F(ViewpointInstancesTest, Rejected)
{
  const char* body = "function body isn't the result type";
  const char* assign = "right side must be a subtype of left side";
  const char* capture = "this capture violates capabilities";

  const struct
  {
    const char* method;
    const char* error;
  } programs[] = {
    // this->C trn can be a trn.
    {"fun box f(s: C val): this->C trn => s", body},
    {"fun box f(s: C ref): this->C trn => s", body},
    {"fun box f(s: C box): this->C trn => s", body},
    // Each is a C val where `this` or W is val.
    {"fun box f[U: D box, V: D trn](s: C box): U->V->this->C ref => s", body},
    {"fun box f[U: D iso, V: D trn](s: C iso) =>\n"
      "    let y: U->V->this->C ref = s", assign},
    {"fun box f[U: D iso, V: D box, W: D trn](s: C tag):\n"
      "    U->V->W->this->C ref => s", body},
    {"fun box f[U: D box, V: D trn, A: C ref](s: A): U->V->this->A => s",
      body},
    {"fun box f[U: D box, V: D trn, A: C ref](s: U->A): U->V->this->A => s",
      body},
    {"fun f[U: D box, V: D trn, W: D #read](s: C box): U->V->W->C ref => s",
      body},
    // For C box, iso->A is a tag.
    {"fun f[A: (C trn | C box)](s: iso->A): A => consume s", body},
    {"fun f[A: (C trn | C box)](s: iso->A) =>\n"
      "    match consume s | let y: A => None end", capture},
    // iso->A is a val for C val, and a tag for C tag.
    {"fun f[A: (C ref | C val)](s: iso->A): C iso => consume s", body},
    {"fun f[A: (C ref | C tag)](s: (iso->A | None)) =>\n"
      "    match consume s | let y: C iso => None end", capture},
    // The iftype leaves two capabilities.
    {"fun f[A: C #read](s: C ref) =>\n"
      "    iftype A <: (C ref | C val) then let y: A = s end", assign},
    {"fun f[A: C #read]() =>\n"
      "    iftype A <: (C ref | C val) then Same[A, C ref] end",
      "type argument is outside its constraint"},
    // Nothing makes B have the same capability as A.
    {"fun f[A: C #read, B: C #read](s: Same[A->C ref, B]) => None",
      "type argument is outside its constraint"},
    // V can be a ref, and iso->B can be a tag.
    {"fun f[V: D #read](s: C val): (V->C ref | None) =>\n"
      "    iftype V <: (D ref | D box) then s end", body},
    {"fun f[B: (D ref | D box)](s: iso->B) => s.view()",
      "receiver type is not a subtype of target type"},
    // Outside the iftype, A can be a String val.
    {"fun f[T: D iso, A: Any #alias](s: val->A): (T^->A | None) =>\n"
      "    iftype A <: String tag then None else consume s end", body},
  };

  for(const auto& p : programs)
  {
    SCOPED_TRACE(p.method);
    TearDown();
    SetUp();
    const char* errs[] = {p.error, NULL};
    DO(test_expected_errors(program(p.method).c_str(), "expr", errs));
  }
}

// Each capability that a viewpoint can have can fit a different member of a
// union. If the type parameter at the end of a viewpoint has a constraint, the
// viewpoint can fit as a view of that constraint.
TEST_F(ViewpointInstancesTest, FitsForEachCapability)
{
  const char* methods[] = {
    // V->C ref is a ref or a val.
    "fun f[V: D #read](s: V->C ref): (C ref | C val | None) =>\n"
    "    iftype V <: (D ref | D val) then s end",
    "fun f[V: D #read](s: V->C ref): U8 =>\n"
    "    iftype V <: (D ref | D val) then\n"
    "      match s | let y: (C ref | C val) => 1 end\n"
    "    else\n"
    "      0\n"
    "    end",
    "fun f[V: D #read, A: C ref](s: V->A) =>\n"
    "    iftype V <: (D ref | D val) then let y: (C ref | Tr val) = s end",

    "fun f[V: D #read](d: V): (C ref | C val | None) =>\n"
    "    iftype V <: (D ref | D val) then d.c end",

    // A type argument for a C #any can't be a C iso^ or a C trn^, so nothing
    // runs these branches.
    "fun f[A: C #any](x: ref->A) =>\n"
    "    iftype A <: C iso^ then let q: A = x end",
    "fun f[A: C #any](x: ref->A) =>\n"
    "    iftype A <: C trn^ then let q: A = x end",

    // A consumed B! is an iso^, and a C iso fits a C tag.
    "fun f[A: C #any*, B: C #any*](x: ref->B!) =>\n"
    "    iftype A <: C iso^ then\n"
    "      iftype B <: A then let y: C val = consume x end\n"
    "    end",
    "fun f[A: C #any*, B: (A | None)](x: ref->B!) =>\n"
    "    iftype A <: C iso^ then let y: (C tag | None) = x end",
    "fun f[A: C #send*](s: Id[A]!) =>\n"
    "    iftype A <: C iso^ then\n"
    "      match consume s | let y: val->A => None end\n"
    "    end",

    // A consumed V->C iso is an iso^ or a val, and each fits a val.
    "fun f[V: D #read](s: V->C iso) =>\n"
    "    iftype V <: (D ref | D val) then let y: C val = consume s end",
    "fun f[V: D #read](s: V->C iso) =>\n"
    "    iftype V <: (D ref | D val) then\n"
    "      let y: (C val | None) = consume s\n"
    "    end",
    "fun f[V: D #read, A: C iso](s: V->A) =>\n"
    "    iftype V <: (D ref | D val) then let y: Tr box = consume s end",

    // V->C trn is a trn, a val or a box.
    "fun f[V: D #read, A: (C trn | C val | C box)]() => None\n"
    "  fun g[V: D #read]() => f[V, V->C trn]()",

    // `this` in a primitive is a val or a box.
    "primitive Q\n"
    "  fun f(x: VB[this->C ref] val) => None",
    "primitive Q\n"
    "  fun f(x: Shared[this->C iso]) => None",
    "primitive Q\n"
    "  fun f[A: (VB[this->C ref] val & Any val)]() => None",
    "primitive Q\n"
    "  fun f[A: Any #any]() =>\n"
    "    iftype A <: (VB[this->C ref] val & Any val) then None end",

    // The constraint of A takes the place of A in the viewpoint.
    "fun f[V: D #read, A: G[V] ref](s: V->A): V->G[V] => s",
    "fun f[A: ((C iso | D ref) & Any ref)](s: val->A): D val => s",
    "fun f[A: (C iso | D ref)](s: val->A) =>\n"
    "    iftype A <: Any ref then let y: D val = s end",

    // box->A is a C tag or a None.
    "fun f[A: (C iso | None)](s: box->A): (A | C tag) => s",
    "fun f[A: (C iso | None)](s: box->A) =>\n"
    "    match s | let y: (A | C tag) => None end",

    // If A is a D box, this->A is a D box or a D val, and both fit A. A None
    // stays a None.
    "fun f[A: (D box | None)](s: this->A): A => s",
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    DO(test_compile(program(method).c_str(), "expr"));
  }
}

TEST_F(ViewpointInstancesTest, FailsForOneCapability)
{
  const char* body = "function body isn't the result type";
  const char* assign = "right side must be a subtype of left side";
  const char* capture = "this capture violates capabilities";
  const char* constraint = "type argument is outside its constraint";
  const char* in_isect = "its type argument is outside its constraint if this";

  const struct
  {
    const char* method;
    const char* error;
  } programs[] = {
    // V can be a box.
    {"fun f[V: D #read](s: V->C ref): (C ref | C val | None) => s", body},
    {"fun f[V: D #read](s: V->C ref) =>\n"
      "    iftype V <: (D ref | D box) then\n"
      "      let y: (C ref | C val) = s\n"
      "    end", assign},
    {"fun f[V: D #read](s: V->C iso) =>\n"
      "    iftype V <: (D ref | D box) then let y: C val = consume s end",
      assign},
    {"fun f[A: (C ref | C val)]() => None\n"
      "  fun g[V: D #read]() => f[V->C ref]()", constraint},

    // `this` in a class can be a ref. In an intersection type, it can be a ref
    // in a primitive too.
    {"fun f(x: VB[this->C ref] val) => None", constraint},
    {"fun f(x: Shared[this->C iso]) => None", constraint},
    {"primitive Q\n"
      "  fun f(x: (VB[this->C ref] val & Any val)) => None", in_isect},
    {"primitive Q\n"
      "  fun f(x: (Id[VB[this->C ref] val] & Any val)) => None", in_isect},
    {"primitive Q\n"
      "  fun f(x: (Src[VB[this->C ref] val] val & Any val)) => None", in_isect},
    {"primitive Q\n"
      "  fun f(x: AndAny[VB[this->C ref] val]) => None", in_isect},
    {"primitive Q\n"
      "  fun f(x: (None | VBAndAny[this->C ref])) => None", in_isect},
    {"primitive Q\n"
      "  fun f[A: Src[(VB[this->C ref] val & Any val)] val]() => None",
      in_isect},
    {"primitive Q\n"
      "  fun f() =>\n"
      "    let x: (None | (VB[this->C ref] val & Any val)) = None", in_isect},

    // s is still in use, so it isn't an iso^.
    {"fun f[V: D #read](s: V->C iso) =>\n"
      "    iftype V <: (D ref | D val) then let y: C val = s end", assign},

    // W isn't V.
    {"fun f[V: D #read, W: D #read, A: G[V] ref](s: W->A): V->G[V] => s",
      body},
    {"fun f[V: D #read, W: D #read, A: G[W] ref](s: V->A): V->G[V] => s",
      body},

    // A can be a C iso, and val->A is a C val then.
    {"fun f[A: (C iso | D ref)](s: val->A): D val => s", body},

    // x is the alias of an iso^ or a trn^, and y is a val.
    {"fun f[A: C #send*](x: Id[ref->A]!) =>\n"
      "    iftype A <: C iso^ then\n"
      "      match x | let y: (val->A | None) => None end\n"
      "    end", capture},
    {"fun f[A: C #any*](x: Id[ref->A]!) =>\n"
      "    iftype A <: C trn^ then\n"
      "      match x | let y: (val->A | None) => None end\n"
      "    end", capture},

    // x can be a C iso or a C trn that is still in use. Only the constraint of
    // A has the `^`, and the constraint of the type parameter in x leads to A.
    {"fun f[A: C #any*, B: C #any*](x: ref->B!) =>\n"
      "    iftype A <: C iso^ then\n"
      "      iftype B <: A then let y: C val = x end\n"
      "    end", assign},
    {"fun f[A: C #any*, B: C #any*](x: ref->B!) =>\n"
      "    iftype A <: C trn^ then\n"
      "      iftype B <: A then let y: C ref = x end\n"
      "    end", assign},
    {"fun f[A: C #any*, B: C #any*](x: iso->B!) =>\n"
      "    iftype A <: C iso^ then\n"
      "      iftype B <: A then match x | let y: C val => None end end\n"
      "    end", capture},
    {"fun f[A: C #any*, B: (A | None)](x: ref->B!) =>\n"
      "    iftype A <: C iso^ then let y: (C val | None) = x end", assign},
    {"fun f[A: C #any*, B: C #any*, Z: C #any*](x: ref->Z!) =>\n"
      "    iftype A <: C iso^ then\n"
      "      iftype B <: A then\n"
      "        iftype Z <: B then let y: C val = x end\n"
      "      end\n"
      "    end", assign},
    {"fun f[A: C #any*, B: C #any*](x: B!) =>\n"
      "    iftype A <: C iso^ then\n"
      "      iftype B <: A then let y: val->A = x end\n"
      "    end", assign},
    {"fun f[A: C #any*, B: C #any*](x: B!) =>\n"
      "    iftype A <: C iso^ then\n"
      "      iftype B <: A then match x | let y: val->A => None end end\n"
      "    end", capture},

    // If A is an iso^ or a trn^, A! is an iso or a trn. x can be a val, a box,
    // or an iso or a trn that is still in use, and none of those fits.
    {"fun f[A: C #any*, B: (A | None)](x: ref->B!) =>\n"
      "    let y: (A! | None) = x", assign},
    {"fun f[A: C #any*, B: (A | None)](x: val->B) =>\n"
      "    iftype A <: C iso^ then let y: (A! | None) = x end", assign},
    {"fun f[A: C #any*, B: (A | None)](x: box->B!) =>\n"
      "    iftype A <: C trn^ then let y: (A! | None) = x end", assign},
    {"fun f[A: C #any*, B: (A | None), Z: B](x: val->Z) =>\n"
      "    iftype A <: C iso^ then let y: (A! | None) = x end", assign},
    {"fun f[A: Any #any*, B: Any #any*](x: ref->B!) =>\n"
      "    iftype A <: C iso^ then\n"
      "      iftype B <: A then let y: (A! | None) = x end\n"
      "    end", assign},
    {"fun f[A: C #send*, B: A, Z: C #any*](x: ref->Z!) =>\n"
      "    iftype A <: C iso^ then\n"
      "      iftype Z <: (A | B) then let y: ref->A! = x end\n"
      "    end", assign},
    {"fun f[A: C #any*, B: ((A & Tr #any*) | None)](x: val->B) =>\n"
      "    iftype A <: C iso^ then let y: (A! | None) = x end", assign},
    {"fun f[A: C #any*, B: Id[(A | None)]](x: val->B) =>\n"
      "    iftype A <: C iso^ then let y: (A! | None) = x end", assign},

    // The same with a written capability. A C val isn't a C iso.
    {"fun f[A: C #any*, B: (A | None)](x: ref->B val) =>\n"
      "    iftype A <: C iso^ then let y: (A! | None) = x end", assign},
    {"fun f[A: C #any*, B: (A | None)](x: box->B val) =>\n"
      "    iftype A <: C trn^ then let y: (A! | None) = x end", assign},
    {"fun f[A: C #any*, B: (A | None)](x: val->B box) =>\n"
      "    iftype A <: C iso^ then let y: (A! | None) = x end", assign},
    {"fun f[A: C #any*, B: (A | None)](x: val->B trn) =>\n"
      "    iftype A <: C trn^ then let y: (A! | None) = x end", assign},
    {"fun f[A: C #any*, B: (A | None)](x: ref->Id[B] val) =>\n"
      "    iftype A <: C iso^ then let y: (A! | None) = x end", assign},
    {"fun f[A: C #any*, B: (A | None)](x: ref->B val): (Id[A]! | None) =>\n"
      "    iftype A <: C iso^ then x else None end", body},
    {"fun f[A: Any #any*, B: Any #any*](x: ref->box->B trn) =>\n"
      "    iftype A <: C iso^ then\n"
      "      iftype B <: A then let y: (A! | None) = x end\n"
      "    end", assign},
    {"fun f[A: C #any*, B: (A | D val)](x: ref->(B val | D val)) =>\n"
      "    iftype A <: C iso^ then let y: (A! | D val) = x end", assign},

    // The written capability is in a constraint.
    {"fun f[A: C #any*, B: (A | None), Z: (B val | None)](x: ref->Z) =>\n"
      "    iftype A <: C iso^ then let y: (A! | None) = x end", assign},
    {"fun f[A: C #any*, B: (A | None), Z: ((B iso & C #any*) | None)]\n"
      "    (x: val->Z)\n"
      "  =>\n"
      "    iftype A <: C iso^ then let y: (A! | None) = x end", assign},

    // If A is an iso^, box->A is a tag and val->A! is a val.
    {"fun f[A: C #send*, B: (A | C val)](x: box->B) => let y: val->A! = x",
      assign},
    {"fun f[A: C #send*, B: (A | C val)](x: ref->box->B^) =>\n"
      "    let y: val->A! = x", assign},

    // s is an Id[A]!, so it can be a C iso or a C trn that is still in use.
    {"fun f[A: C #send*](s: Id[A]!) =>\n"
      "    iftype A <: C iso^ then match s | let y: val->A => None end end",
      capture},
    {"fun f[A: C #send*](s: Id[A]!) =>\n"
      "    iftype A <: C iso^ then try s as val->A end end", capture},
    {"fun f[A: C #any*](s: Id[A]!) =>\n"
      "    iftype A <: C trn^ then match s | let y: val->A => None end end",
      capture},

    // box->A can be a C tag.
    {"fun f[A: (C iso | None)](s: box->A) =>\n"
      "    match s | let y: (A | C box) => None end", capture},
  };

  for(const auto& p : programs)
  {
    SCOPED_TRACE(p.method);
    TearDown();
    SetUp();
    const char* errs[] = {p.error, NULL};
    DO(test_expected_errors(program(p.method).c_str(), "expr", errs));
  }
}

// The type argument for A is always one concrete type if A has a constraint
// that is a class. With `B: A`, B has the same type argument then. With
// `B: A!`, its capability follows from A's. If A's constraint is a trait, A's
// type argument can be a union, but a B is still a part of it.
TEST_F(ViewpointInstancesTest, LinkedTypeParametersAccepted)
{
  const char* methods[] = {
    // A type argument for a constraint that is a viewpoint.
    "fun f[A: C #read, B: A](s: Same[A->C ref, B]) => None",
    "fun f[A: C #read, B: A](s: Same[B->C ref, A]) => None",

    // An alias in a constraint links the two type parameters too.
    "fun f[A: C #read, B: C #read, E: (Id[A] & Id[B])](s: Src[B->E] box):\n"
    "    A->A => s.take()",
    "fun f[A: C #read, B: Id[A], E: Id[A]](s: Src[E->B] box): B->B =>\n"
    "    s.take()",

    "fun f[T: D iso, A: C #any*, B: A](s: Src[T->B] box): T->A => s.take()",
    "fun f[T: D iso, A: C #any*, B: A](s: Src[T^->B!] box): T^->A! =>\n"
    "    s.take()",
    "fun f[V: D ref, W: D box, A: C #any, B: A](s: Src[V->B] box): W->A =>\n"
    "    s.take()",
    "fun f[T: D iso, A: C #any*, X: A, B: X](s: Src[T->B!] box): T->A! =>\n"
    "    s.take()",
    "fun f[T: D iso, A: C #any*, B: (A & C #send)](s: Src[T->B] box): T->A =>\n"
    "    s.take()",

    // B is a tag for an A that is an iso or a tag.
    "fun f[T: D iso, A: C #any, B: A!](s: Src[T->B] box): T->A! => s.take()",
    "fun f[T: D iso, A: C #any*, B: A!](s: Src[T^->B] box): T^->A! =>\n"
    "    s.take()",

    // In the branch, both A and B can only be a tag.
    "fun f[T: D iso, A: C #any*, B: A](s: Src[T->B] box): T->A ? =>\n"
    "    iftype B <: C tag then s.take() else error end",
    "fun f[T: D iso, A: C #any*, B: A](s: Src[B] box): T->A ? =>\n"
    "    iftype A <: C tag then s.take() else error end",

    // As above, for an A that can be a union.
    "fun f[T: D iso, A: Tr #any*, B: A](s: Src[T->B] box): T->A => s.take()",
    "fun f[T: D iso, A: Tr #any*, B: (A & Tr #send)](s: Src[T->B] box):\n"
    "    T->A => s.take()",
    "fun f[T: D iso, A: Tr #any, B: A!](s: Src[T->B] box): T->A! =>\n"
    "    s.take()",

    // A match needs the same.
    "fun f[A: C #read, B: A](s: Src[B!] box) =>\n"
    "    match s.take() | let y: box->A^ => None end",
    "fun f[A: Tr #any*, B: (A! & Tr #read)](s: Src[ref->B!] box) =>\n"
    "    match s.take() | let y: box->A! => None end",

    // B and E are bounded by the same type parameter.
    "fun f[A: C #read, B: A, E: A](s: E->B): E->A => s",
    "fun f[A: C #read, B: A, E: A](s: iso->E, t: D box): iso->A =>\n"
    "    consume s",
    "fun f[A: Tr #read, B: A, E: (A & C #read)](s: E->B): E->A => s",
    "fun f[A: C #read, B: C #read, E: (A & B)](s: Src[A->E!] box):\n"
    "    ref->A->B! => s.take()",
    "fun f[A: C #read, B: C #read, E: (A & B)](s: Src[B->E] box): A->A =>\n"
    "    s.take()",
    "fun f[A: C #read, B: A, E: A](s: Src[E->B] box): B->B => s.take()",
    "fun f[A: C #any, B: C #read](s: Src[B->Id[A!]!] box): Id[A!]! ? =>\n"
    "    iftype B <: A then s.take() else error end",
    "fun f[A: C #read, B: A](s: Src[A->Id[B!]!] box) =>\n"
    "    match s.take() | let y: A->Id[A!]! => None end",

    // A union of B and a viewpoint of A is only the viewpoint of A.
    "fun f[A: D #read, B: A](p: B, r: ref->A, q: Bool): C box =>\n"
    "    let s = if q then p else r end\n"
    "    s.c",
    "fun f[A: C #read, B: A](s: (B | ref->A)) =>\n"
    "    match s | let y: A => None end",
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    DO(test_compile(program(method).c_str(), "expr"));
  }
}

TEST_F(ViewpointInstancesTest, LinkedTypeParametersRejected)
{
  const char* methods[] = {
    // An alias in a constraint links the two type parameters too.
    "fun f[T: D iso, A: C #any*, B: Id[A]](\n"
    "    s: Src[T^->Id[B!]!] box): T^->A! => s.take()",
    "fun f[T: D iso, A: C #send*, X: Id[A], B: Id[X]](\n"
    "    s: Src[T->Id[B!]!] box): T->A! => s.take()",
    "fun f[T: D iso, A: C #send*, B: Id[A]](s: Src[box->B] box): T^->A! =>\n"
    "    s.take()",

    // When A is a C iso^, the value is a tag, and the result type is an iso or
    // a val.
    "fun f[T: D iso, A: C #any*, B: A](s: Src[T^->Id[B!]!] box): T^->A! =>\n"
    "    s.take()",
    "fun f[V: D val, A: C #any*, B: A](s: Src[V->Id[B!]!] box): V->A! =>\n"
    "    s.take()",
    "fun f[T: D iso, A: C #send*, X: A, B: X](s: Src[T->Id[B!]!] box):\n"
    "    T->A! => s.take()",
    "fun f[T: D iso, A: C #any*, B: A](s: Src[Id[B!]!] box): T->A! ? =>\n"
    "    iftype A <: C iso^ then s.take() else error end",
    "fun f[T: D iso, A: C #any*, B: A](s: Src[T->Id[B!]!] box): A! ? =>\n"
    "    iftype B <: C iso^ then s.take() else error end",

    // When A is a C iso, B is a tag.
    "fun f[T: D iso, A: C #any, B: A!](s: Src[T->B] box): T->A => s.take()",
    "fun f[A: C #any, B: A!, V: D val](s: Src[V->B] box): V->A => s.take()",

    // The two are a tag and an iso for an A that is a C iso^.
    "fun f[T: D iso, A: C #send*, B: A](s: Src[box->B] box): T^->A! =>\n"
    "    s.take()",

    // B's type argument can be a subtype of the one for A, so an A isn't a B.
    "fun f[T: D box, A: Tr #any, B: A](s: Src[T->A] box): T->B => s.take()",
    "fun f[T: D iso, A: Tr #any*, B: A](s: Src[T^->A!] box): T^->B! =>\n"
    "    s.take()",
    "fun f[T: D iso, A: Tr #any, B: A!](s: Src[T->A!] box): T->B => s.take()",

    // A can be a (C val | D ref), and B a C val. That B is a val says nothing
    // about the D ref.
    "fun f[A: Any #read, B: (A & C #read)](s: B->A): A => s",
    "fun f[A: Any #read, B: (A & C #read)](s: A): B->A => s",
    "fun f[A: Any #read, B: A, E: (B & C #read)](s: E->A): A => s",

    // A's type argument can be a union, and B's only a part of it.
    "fun f[A: (C ref | C val), B: A](s: ref->A): ref->B => s",
    "fun f[T: D iso, A: Tr ref, B: A](s: Src[T->A] box): T->B => s.take()",
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    const char* errs[] = {"function body isn't the result type", NULL};
    DO(test_expected_errors(program(method).c_str(), "expr", errs));
  }
}

// A box method that is called on a consumed iso or trn has a ref as `this`. A
// view through an iso^ or a trn^ could be a val and a ref of the same object.
TEST_F(ViewpointInstancesTest, ReceiverThatCanBeIsolated)
{
  const char* methods[] = {
    "fun f[A: (D iso | D trn)](d: A): C val => (consume d).view()",
    "fun f[A: (D trn | D val)](d: A): C val => (consume d).view()",
    "fun f[A: (D trn | D val)](d: A): C ref => (consume d).view()",
    "fun f[A: (D iso | D trn)](d: A): (C val, C ref) => (consume d).pair()",
    "fun f[A: D #any](d: A): (C val | None) =>\n"
    "    iftype A <: (D iso | D trn) then (consume d).view() end",
    "fun f[A: (D trn | D val)](d: ref->A): (C ref, C ref) =>\n"
    "    (consume d).pair()",
    "fun f[A: (F #any & (F iso | F trn))](x: A): (C val, C ref) =>\n"
    "    (consume x).d.pair()",
    "fun f[A: F #any](x: A): ((C val, C ref) | None) =>\n"
    "    iftype A <: (F iso | F trn) then (consume x).d.pair() end",
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    const char* errs[] = {"function body isn't the result type", NULL};
    DO(test_expected_errors(program(method).c_str(), "expr", errs));
  }

  // The value is still there after a `.>`, so `this` is a box for a trn.
  const char* chains[] = {
    "fun f[A: (D iso | D trn)](d: A, g: {(C ref)}): A =>\n"
    "    (consume d) .> each(g)",
    "fun f[A: (D trn | D val)](d: A, g: {(C ref)}): A =>\n"
    "    (consume d) .> each(g)",

    // The caller keeps a trn, so `this` isn't a val for all type arguments.
    "fun f[A: (D trn | D val)](d: trn->A, g: {(C val)}): Id[trn->A]^ =>\n"
    "    (consume d) .> each(g)",
    "fun f[A: (D ref | D val)](d: trn->A, g: {(C val)}): Id[trn->A]^ =>\n"
    "    (consume d) .> each(g)",
    "fun f[A: (D trn | D val), V: D trn](d: V->A, g: {(C val)}):\n"
    "    Id[V->A]^\n"
    "  =>\n"
    "    (consume d) .> each(g)",
    "fun f[A: (D trn | D val)](d: Src[Id[trn->A]^] box, g: {(C val)}):\n"
    "    Id[trn->A]^\n"
    "  =>\n"
    "    d.take() .> each(g)",

    // The caller can still change x after the call.
    "fun f[A: (F #any & (F trn | F val))](x: A, g: {(C val)}): A^ =>\n"
    "    x.d.each(g)\n"
    "    consume x",
    "fun f[A: (F #any & (F trn | F ref))](x: A, g: {(C ref)}): A^ =>\n"
    "    x.d .> each(g)\n"
    "    consume x",
  };

  for(const char* method : chains)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    const char* errs[] = {"argument not assignable to parameter", NULL};
    DO(test_expected_errors(program(method).c_str(), "expr", errs));
  }

  const char* matches[] = {
    "fun f[A: (D iso | D trn)](d: A) =>\n"
    "    match (consume d).view() | let y: C val => None end",
    "fun f[A: (D iso | D trn)](d: A) =>\n"
    "    match (consume d).pair()\n"
    "    | (let v: C val, let r: C ref) => None\n"
    "    end",
    "fun f[A: (D iso | D trn)](d: ref->A) =>\n"
    "    match (consume d).pair()\n"
    "    | (let v: C val, let r: C ref) => None\n"
    "    end",
    "fun f[A: (D iso | D trn)](d: Id[A]) =>\n"
    "    match (consume d).pair()\n"
    "    | (let v: C val, let r: C ref) => None\n"
    "    end",
    "fun f[A: D #any*](s: Src[A] box) =>\n"
    "    iftype A <: (D iso^ | D trn^) then\n"
    "      match s.take().pair()\n"
    "      | (let v: C val, let r: C ref) => None\n"
    "      end\n"
    "    end",
  };

  for(const char* method : matches)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    const char* errs[] = {"this capture violates capabilities", NULL};
    DO(test_expected_errors(program(method).c_str(), "expr", errs));
  }
}

TEST_F(ViewpointInstancesTest, LinkedTypeParametersInMatchRejected)
{
  const char* methods[] = {
    "fun f[A: Any #read, B: (A & C #read)](s: B->A) =>\n"
    "    match s | let y: A => None end",

    // B is a C iso for an A that is a C iso^, but a val sees a C val.
    "fun f[V: D #read, A: C #any*, B: A!](s: Src[V->A] box) =>\n"
    "    iftype A <: (C iso^ | C val) then\n"
    "      match s.take() | let y: B => None end\n"
    "    end",
    "fun f[A: C #send*, B: A!](s: Src[this->A] box) =>\n"
    "    iftype A <: C iso^ then\n"
    "      match s.take() | let y: B => None end\n"
    "    end",
    "fun f[V: D #read, A: C #any*, B: A!](s: Src[V->A] box) =>\n"
    "    iftype A <: (C trn^ | C ref) then\n"
    "      match s.take() | let y: ref->B => None end\n"
    "    end",

    // x is the alias of an iso, and y is a val.
    "fun f[A: C #send*](x: Id[ref->A]!) =>\n"
    "    iftype A <: C iso^ then\n"
    "      match x | let y: val->A => None end\n"
    "    end",
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    const char* errs[] = {"this capture violates capabilities", NULL};
    DO(test_expected_errors(program(method).c_str(), "expr", errs));
  }
}

// With B: (A | None), B's type argument can be a part of A's. A value that is
// seen through a viewpoint can then have the type of a B, but a capability that
// a B doesn't allow.
TEST_F(ViewpointInstancesTest, PartOfTypeParameterInMatchRejected)
{
  const char* methods[] = {
    "fun f[A: (C ref | C val), B: (A | None)](x: iso->A) =>\n"
    "    match consume x | let y: B => None end",
    "fun f[A: (C iso | C val), B: (None | A)](x: box->A!) =>\n"
    "    match x | let y: B! => None end",
    "fun f[A: (C iso | C val), E: A, B: (None | E)](x: box->E!) =>\n"
    "    match x | let y: B! => None end",
    "fun f[A: Id[(C iso | C val)], B: (None | A)](x: box->A!) =>\n"
    "    match x | let y: B! => None end",
    "fun f[A: Tr #send, B: (None | A)](x: box->A!) =>\n"
    "    match x | let y: B! => None end",

    // The viewpoint doesn't change a capability, or is only on the pattern.
    "fun f[A: (C box | C val), B: (None | A)](x: box->A) =>\n"
    "    match x | let y: B => None end",
    "fun f[A: (C trn | C val), B: (None | A)](x: A) =>\n"
    "    match x | let y: trn->B! => None end",

    // A's constraint allows every type.
    "fun f[A: Any #read, B: (None | A)](x: iso->A) =>\n"
    "    match consume x | let y: B => None end",

    // Only one member of the union is for a C val.
    "fun f[A: (C box | C val), B: (A & (Tr box | Tr val))](x: box->A) =>\n"
    "    match x | let y: B => None end",
    "fun f[A: (C box | C val), B: (None | (A & (Tr box | Tr val)))](\n"
    "    x: box->A) => match x | let y: B => None end",

    // A C can have the type of the second member.
    "fun f[A: (C iso | Tr val), B: (None | A)](x: box->A!) =>\n"
    "    match x | let y: B! => None end",
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    const char* errs[] = {"this capture violates capabilities", NULL};
    DO(test_expected_errors(program(method).c_str(), "expr", errs));
  }
}

TEST_F(ViewpointInstancesTest, PartOfTypeParameterInMatchAccepted)
{
  const char* methods[] = {
    // Each capability of the operand fits each one of B.
    "fun f[A: (C tag | C val), B: ((A & Tr #read) | None)](x: box->A) =>\n"
    "    iftype A <: Tr #read then\n"
    "      match x | let y: B => None end\n"
    "    end",

    // Each type in A has one capability.
    "fun f[A: (C iso | None), B: (None | A)](x: box->A!) =>\n"
    "    match x | let y: B! => None end",
    "fun f[A: (C iso | D val | None), E: A, B: (E | None)](x: box->E!) =>\n"
    "    match x | let y: B! => None end",
    "fun f[A: Id[(C iso | None)], B: (None | A)](x: box->A!) =>\n"
    "    match x | let y: B! => None end",

    "fun f[A: (Tr iso | None), B: (None | A)](x: box->A!) =>\n"
    "    match x | let y: B! => None end",
    "fun f[A: (G[C] iso | G[D] val), B: (None | A)](x: box->A!) =>\n"
    "    match x | let y: B! => None end",

    // A's type argument is always one concrete type.
    "fun f[A: C #send, B: (A | None)](x: box->A!) =>\n"
    "    match x | let y: B! => None end",
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    DO(test_compile(program(method).c_str(), "expr"));
  }
}

// The bounds show that D's methods fit. A check of each method for each
// capability that the type parameters can have takes time exponential in the
// number of type parameters.
TEST_F(ViewpointInstancesTest, ManyMethodsWithNestedViewpoints)
{
  const std::string params = "T0: Q #read, T1: Q #read, T2: Q #read, "
    "T3: Q #read, T4: Q #read, T5: Q #read";
  const std::string result =
    "T0->T1->T2->T3->T4->T5->J[T0, T1, T2, T3, T4, T5] box";
  std::string interface_methods;
  std::string class_methods;

  for(int i = 0; i < 40; i++)
  {
    const std::string name = "  fun m" + std::to_string(i) + "(): ";
    interface_methods += name + result + "\n";
    class_methods += name + "D val => recover D end\n";
  }

  const std::string src =
    "class Q\n"
    "interface J[" + params + "]\n" + interface_methods +
    "class D\n" + class_methods +
    "primitive P\n"
    "  fun f[" + params + "](x: D val): " + result + " => x\n";

  DO(test_compile(src.c_str(), "expr"));
}

// Errors that follow from an exact comparison.
TEST_F(ViewpointInstancesTest, NewErrors)
{
  const char* const programs[][2] = {
    // `this` of a primitive is a val or a box.
    {"primitive Q\n"
     "  fun f(c: C val): String =>\n"
     "    match c | let v: this->C ref => \"a\" else \"b\" end",
     "match is exhaustive, the else clause is unreachable"},
    {"primitive Q\n"
     "  fun f(c: C val): String =>\n"
     "    match c | let v: this->C ref => \"a\" | let t: C tag => \"b\" end",
     "match contains unreachable cases"},
    {"primitive Q\n"
     "  fun f(c: C val): (this->C ref | None) =>\n"
     "    try c as this->C ref end",
     "Cannot cast to subtype"},

    // s is a C ref or a C val, and the pattern takes both.
    {"fun f[V: D #read](s: V->C ref) =>\n"
     "    iftype V <: (D ref | D val) then\n"
     "      match s | let y: (C ref | C val) => None else None end\n"
     "    end",
     "match is exhaustive, the else clause is unreachable"},
    {"fun f[V: D #read](s: V->C ref) =>\n"
     "    iftype V <: (D ref | D val) then\n"
     "      match s\n"
     "      | let y: (C ref | C val) => None\n"
     "      | let z: Any tag => None\n"
     "      end\n"
     "    end",
     "match contains unreachable cases"},
    {"fun f[V: D #read](s: V->C ref): (C ref | C val | None) =>\n"
     "    iftype V <: (D ref | D val) then\n"
     "      try s as (C ref | C val) else None end\n"
     "    end",
     "Cannot cast to subtype"},

    // Some type arguments for A are an iso.
    {"fun f[A: C #send](s: (A | None)): (A | None) =>\n"
     "    iftype A <: (C iso | C tag) then\n"
     "      try s as A^ else None end\n"
     "    else\n"
     "      None\n"
     "    end",
     "this capture violates capabilities"},
  };

  for(size_t i = 0; i < (sizeof(programs) / sizeof(programs[0])); i++)
  {
    SCOPED_TRACE(programs[i][0]);
    TearDown();
    SetUp();
    const char* errs[] = {programs[i][1], NULL};
    DO(test_expected_errors(program(programs[i][0]).c_str(), "expr", errs));
  }
}

// TODO(#7575): these should compile, because K->B fits for each capability of K.
// ponyc doesn't compare those if B has a written capability.
TEST_F(ViewpointInstancesTest, WrittenCapabilityRejected)
{
  const char* const programs[][2] =
  {
    {"fun f[K: C #read, B: C #any](s: K->B ref): (C ref | C val | None) =>\n"
      "    iftype K <: (C ref | C val) then s end",
      "function body isn't the result type"},
    {"fun f[K: C #read, B: C #any](s: K->B iso) =>\n"
      "    iftype K <: (C ref | C val) then let y: C val = consume s end",
      "right side must be a subtype of left side"}
  };

  for(const auto& row : programs)
  {
    SCOPED_TRACE(row[0]);
    TearDown();
    SetUp();
    const char* errs[] = {row[1], NULL};
    DO(test_expected_errors(program(row[0]).c_str(), "expr", errs));
  }
}

// trn->A and C trn are both a C trn if A can only be a ref. But a union keeps
// types that are equal and written differently.
TEST_F(ViewpointInstancesTest, EqualTypesStayApartInUnion)
{
  const std::string start =
    "fun f[A: C #read](a: trn->A, b: C trn, q: Bool): U8 =>\n"
    "    iftype A <: (C ref | C tag) then\n";
  const std::string end =
    " = if q then consume a else consume b end\n"
    "      c.n\n"
    "    else\n"
    "      0\n"
    "    end";
  const char* errs[] = {"can't lookup field n in trn->A",
    "can't lookup field n in C trn", NULL};

  DO(test_expected_errors(program((start + "      let c" + end).c_str())
    .c_str(), "expr", errs));

  TearDown();
  SetUp();
  DO(test_compile(program((start + "      let c: C box" + end).c_str())
    .c_str(), "expr"));
}

TEST_F(ViewpointInstancesTest, CodeForEachTypeArgument)
{
  std::string src = program(
    "fun view[A: (D iso | D trn)](d: A): C box => (consume d).view()\n"
    "  fun keep[A: (C trn | C ref)](c: iso->A): A => consume c\n"
    "  fun pick[A: (C iso | None)](s: A): U8 =>\n"
    "    match consume s | let y: A => 1 end\n"
    "  fun read[A: C #any](a: A): U8 =>\n"
    "    iftype A <: (C trn | C ref) then a.n else 0 end\n"
    "  fun call_all() =>\n"
    "    view[D iso](recover D end)\n"
    "    view[D trn](recover D end)\n"
    "    keep[C trn](recover C end)\n"
    "    keep[C ref](recover C end)\n"
    "    pick[C iso](recover C end)\n"
    "    pick[None](None)\n"
    "    read[C trn](recover C end)\n"
    "    read[C ref](C)\n"
    "    read[C tag](C)");
  const std::string main = "actor Main\n  new create(env: Env) => ";
  src.replace(src.find(main), main.size() + 4, main + "P.call_all()");

  DO(test_compile(src.c_str(), "ir"));
}
