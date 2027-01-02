#include <gtest/gtest.h>
#include <platform.h>
#include <expr/call.h>
#include <expr/control.h>
#include <type/alias.h>
#include <type/cap.h>
#include <type/viewpoint.h>

#include <cstring>
#include <vector>

#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "expr"))
#define TEST_COMPILE_IR(src) DO(test_compile(src, "ir"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }


class RecoverTest : public PassTest
{};


TEST_F(RecoverTest, CanRecover_NewRefToIso)
{
  const char* src =
    "class Class\n"
    "  new ref create() => None\n"

    "primitive Prim\n"
    "  fun apply(): Class iso =>\n"
    "    recover iso Class end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanRecover_NewRefToVal)
{
  const char* src =
    "class Class\n"
    "  new ref create() => None\n"

    "primitive Prim\n"
    "  fun apply(): Class val =>\n"
    "    recover val Class end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantRecover_NewValToIso)
{
  const char* src =
    "class Class\n"
    "  new val create() => None\n"

    "primitive Prim\n"
    "  fun apply(): Class iso =>\n"
    "    recover iso Class end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_NewTagToVal)
{
  const char* src =
    "class Class\n"
    "  new tag create() => None\n"

    "primitive Prim\n"
    "  fun apply(): Class val =>\n"
    "    recover val Class end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

TEST_F(RecoverTest, CanSee_LetLocalRefAsTag)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "primitive Prim\n"
    "  fun apply(): Wrap iso =>\n"
    "    let inner: Inner ref = Inner\n"
    "    recover Wrap(inner) end";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(RecoverTest, CanAccess_LetLocalVal)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "primitive Prim\n"
    "  fun apply(): Wrap iso =>\n"
    "    let inner: Inner val = Inner\n"
    "    recover Wrap(inner) end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanAccess_LetLocalConsumedIso)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "primitive Prim\n"
    "  fun apply(): Wrap iso =>\n"
    "    let inner: Inner iso = Inner\n"
    "    recover Wrap(consume inner) end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanSee_VarLocalRefAsTag)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "primitive Prim\n"
    "  fun apply(): Wrap iso =>\n"
    "    var inner: Inner ref = Inner\n"
    "    recover Wrap(inner) end";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(RecoverTest, CanAccess_VarLocalVal)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "primitive Prim\n"
    "  fun apply(): Wrap iso =>\n"
    "    var inner: Inner val = Inner\n"
    "    recover Wrap(inner) end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanAccess_VarLocalConsumedIso)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "primitive Prim\n"
    "  fun apply(): Wrap iso =>\n"
    "    var inner: Inner iso = Inner\n"
    "    recover Wrap(consume inner) end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanSee_ParamRefAsTag)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "primitive Prim\n"
    "  fun apply(inner: Inner ref): Wrap iso =>\n"
    "    recover Wrap(inner) end";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(RecoverTest, CanAccess_ParamVal)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "primitive Prim\n"
    "  fun apply(inner: Inner val): Wrap iso =>\n"
    "    recover Wrap(inner) end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanAccess_ParamConsumedIso)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "primitive Prim\n"
    "  fun apply(inner: Inner iso): Wrap iso =>\n"
    "    recover Wrap(consume inner) end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanAccess_LetFieldVal)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "class Class\n"
    "  let inner: Inner val = Inner\n"
    "  fun apply(): Wrap iso =>\n"
    "    recover Wrap(inner) end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanAccess_VarFieldVal)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "class Class\n"
    "  var inner: Inner val = Inner\n"
    "  fun apply(): Wrap iso =>\n"
    "    recover Wrap(inner) end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanAccess_EmbedFieldVal)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "class Class\n"
    "  embed inner: Inner val = Inner\n"
    "  fun apply(): Wrap iso =>\n"
    "    recover Wrap(inner) end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanAccess_FunReturnVal)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "class Class\n"
    "  fun inner(): Inner val => Inner\n"
    "  fun apply(): Wrap iso =>\n"
    "    recover Wrap(inner()) end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanAccess_FieldExplicitThis)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "class Class\n"
    "  let inner: Inner val = Inner\n"
    "  fun apply(): Wrap iso =>\n"
    "    recover Wrap(this.inner) end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantAccess_NonSendableField)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "class Class\n"
    "  let inner: Inner = Inner\n"
    "  fun apply(): Wrap iso =>\n"
    "    recover Wrap(inner) end";

  TEST_ERRORS_1(src, "can't access non-sendable field of non-sendable object");
}

// Issue #4244
TEST_F(RecoverTest, CantRecover_BoxFieldToVal_V1)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "  let f: Foo box\n"
    "  new create(f': Foo box) => f = f'\n"
    "  fun get_f(): Foo val => recover val f end\n";

  TEST_ERRORS_1(src, "can't access non-sendable field of non-sendable object inside of a recover expression");
}

// Issue #4244
TEST_F(RecoverTest, CantRecover_BoxFieldToVal_V2)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "  let f: Foo box\n"
    "  new create(f': Foo box) => f = f'\n"
    "  fun get_f(): Foo val =>\n"
    "    let b: this->(Bar box) = this\n"
    "    recover val b.f end\n";

  TEST_ERRORS_1(src, "can't access non-sendable field of non-sendable object inside of a recover expression");
}

// Issue #4244
TEST_F(RecoverTest, CantRecover_BoxFieldToVal_V3)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "  let f: Foo box\n"
    "  new create(f': Foo box) => f = f'\n"
    "  fun get_f(): Foo val =>\n"
    "    let b: Bar box = this\n"
    "    recover val b.f end\n";

  TEST_ERRORS_1(src, "can't access non-sendable field of non-sendable object inside of a recover expression");
}

TEST_F(RecoverTest, CantAccess_AssignedField)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "class Class\n"
    "  var inner: Inner iso = recover Inner end\n"
    "  fun ref apply(): Wrap iso =>\n"
    "    recover Wrap(inner = recover Inner end) end";

  TEST_ERRORS_2(src, "can't assign to field of non-sendable object",
    "left side must be something that can be assigned to");
}

TEST_F(RecoverTest, CantAccess_ThisOriginallyTagField)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "class Class\n"
    "  let inner: Inner val = Inner\n"
    "  fun tag apply(): Wrap iso =>\n"
    "    recover Wrap(inner) end";

  TEST_ERRORS_1(src, "can't read a field through Class tag");
}

TEST_F(RecoverTest, CantAccess_LocalOriginallyTagField)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "class Class\n"
    "  let inner: Inner val = Inner\n"
    "  fun apply(): Wrap iso =>\n"
    "    let c: Class tag = Class\n"
    "    recover Wrap(c.inner) end";

  TEST_ERRORS_1(src, "can't read a field through Class tag");
}

TEST_F(RecoverTest, CantAccess_ParamOriginallyTagField)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "class Class\n"
    "  let inner: Inner val = Inner\n"
    "  fun apply(c: Class tag): Wrap iso =>\n"
    "    recover Wrap(c.inner) end";

  TEST_ERRORS_1(src, "can't read a field through Class tag");
}

TEST_F(RecoverTest, CanAccess_LocalSendableField)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "class Class\n"
    "  let inner: Inner val = Inner\n"
    "  fun apply(): Wrap iso =>\n"
    "    let c: Class ref = Class\n"
    "    recover Wrap(c.inner) end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanAccess_ParamSendableField)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "class Class\n"
    "  let inner: Inner val = Inner\n"
    "  fun apply(c: Class ref): Wrap iso =>\n"
    "    recover Wrap(c.inner) end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanAccess_MutableMethod)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "class Class\n"
    "  fun ref inner(): Inner val => Inner\n"
    "  fun ref apply(): Wrap iso =>\n"
    "    recover Wrap(inner()) end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantAccess_MethodArgNonSendable)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "class Class\n"
    "  new create() => None\n"
    "  fun inner(c: Class): Inner val => Inner\n"
    "  fun apply(): Wrap iso =>\n"
    "    recover Wrap(inner(Class)) end";

  TEST_ERRORS_1(src, "can't call method on non-sendable object");
}

TEST_F(RecoverTest, CantAccess_MethodReturnNonSendable)
{
  const char* src =
    "class Inner\n"
    "class Wrap\n"
    "  new create(s: Inner box) => None\n"

    "class Class\n"
    "  fun inner(): Inner => Inner\n"
    "  fun apply(): Wrap iso =>\n"
    "    recover Wrap(inner()) end";

  TEST_ERRORS_1(src, "can't call method on non-sendable object");
}

TEST_F(RecoverTest, CantAccess_NonSendableLocalAssigned)
{
  const char* src =
    "class Foo\n"
    "  fun apply() =>\n"
    "    var nonlocal: String ref = String\n"
    "    recover\n"
    "      nonlocal = String\n"
    "    end";

  TEST_ERRORS_2(src, "can't access a non-sendable local defined outside",
    "left side must be something that can be assigned to");
}

TEST_F(RecoverTest, CanAccess_LocalAssigned)
{
  const char* src =
    "class Foo\n"
    "  fun apply() =>\n"
    "    recover\n"
    "      var local: String ref = String\n"
    "      local = String\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantWrite_NonLocalField)
{
  const char* src =
    "class StringRef\n"
    "  var str: String = String\n"
    "class Foo\n"
    "  fun apply() =>\n"
    "    var nonlocal: StringRef ref = StringRef\n"
    "    recover\n"
    "      nonlocal.str = String\n"
    "    end";

  TEST_ERRORS_2(src, "can't assign to field of non-sendable object",
    "left side must be something that can be assigned to");
}

TEST_F(RecoverTest, CanAccess_LocalField)
{
  const char* src =
    "class StringRef\n"
    "  var str: String = String\n"
    "class Foo\n"
    "  fun apply() =>\n"
    "    recover\n"
    "      var local: StringRef ref = StringRef\n"
    "      local.str = String\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanAccess_DeepLocalFields)
{
  const char* src =
    "class StringRef\n"
    "  var str: String ref = String\n"
    "class StringRefRef\n"
    "  var strref: StringRef = StringRef\n"
    "class Foo\n"
    "  fun apply() =>\n"
    "    recover\n"
    "      var local: StringRefRef ref = StringRefRef\n"
    "      local.strref.str = String\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantWrite_This_NonSendable)
{
  const char* src =
    "class StringRef\n"
    "  var str: String ref = String\n"
    "  fun apply() =>\n"
    "    recover\n"
    "      let str': String ref = String\n"
    "      this.str = str'\n"
    "    end";

  TEST_ERRORS_2(src, "can't access non-sendable field of non-sendable "
            "object inside of a recover expression",
    "left side must be something that can be assigned to");
}

TEST_F(RecoverTest, CanDoPartialApplication_TagWithLowerToTag)
{
  const char* src =
    "class Class\n"
    "  fun tag func() => None"
    "  fun apply() =>\n"
    "    recover this~func() end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantDoPartialApplication_RefWithLowerToTag)
{
  const char* src =
    "class Class\n"
    "  fun ref func() => None"
    "  fun apply() =>\n"
    "    recover this~func() end";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(RecoverTest, CantRecover_TupleMutableAlias)
{
  const char* src =
    "class Foo\n"
    "  fun apply() =>\n"
    "    let x: (Foo, Foo) = recover\n"
    "      let y: Foo = Foo\n"
    "      (y, y)\n"
    "    end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

TEST_F(RecoverTest, CanRecover_TupleMutableSingleLift)
{
  const char* src =
    "class Foo\n"
    "  fun apply() =>\n"
    "    let x: (Foo iso, Foo iso) = recover\n"
    "      let y: Foo = Foo\n"
    "      (y, Foo)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantRecover_TupleMutableMultipleLifts)
{
  const char* src =
    "class Foo\n"
    "  fun apply() =>\n"
    "    let x: (Foo iso, Foo iso) = recover\n"
    "      let y: Foo = Foo\n"
    "      (y, y)\n"
    "    end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

TEST_F(RecoverTest, CanRecover_TupleMutableToImmutable)
{
  const char* src =
    "class Foo\n"
    "  fun apply() =>\n"
    "    let x: (Foo val, Foo val) = recover val\n"
    "      let y: Foo = Foo\n"
    "      (y, y)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantRecover_TupleMutableToMutableAndImmutable)
{
  const char* src =
    "class Foo\n"
    "  fun apply() =>\n"
    "    let x: (Foo iso, Foo val) = recover\n"
    "      let y: Foo = Foo\n"
    "      let z: Foo box = Foo\n"
    "      (y, z)\n"
    "    end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_TupleInUnionAlias)
{
  const char* src =
    "class Foo\n"
    "  fun apply() =>\n"
    "    let x: (Foo iso | (Foo, Foo)) = recover\n"
    "      let y: Foo = Foo\n"
    "      let z: (Foo | (Foo, Foo)) = (y, y)\n"
    "      z\n"
    "    end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

TEST_F(RecoverTest, CanRecover_TupleInUnionSingleLift)
{
  const char* src =
    "class Foo\n"
    "  fun apply() =>\n"
    "    let x: (Foo iso | (Foo iso, Foo iso)) = recover\n"
    "      let y: Foo = Foo\n"
    "      let z: (Foo | (Foo, Foo iso)) = (y, Foo)\n"
    "      consume z\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantRecover_TupleInUnionMultipleLifts)
{
  const char* src =
    "class Foo\n"
    "  fun apply() =>\n"
    "    let x: (Foo iso | (Foo iso, Foo iso)) = recover\n"
    "      let y: Foo = Foo\n"
    "      let z: (Foo | (Foo, Foo)) = (y, y)\n"
    "      z\n"
    "    end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

TEST_F(RecoverTest, CantReturnTrn_TrnAutoRecovery)
{
  const char* src =
    "class A\n"
    "class Extract\n"
    "  var a: A trn = A\n"
    "  fun ref extract_trn(): A trn^ =>\n"
    "    a = A\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let bad = recover trn Extract end\n"
    "    let a_trn: A trn = bad.extract_trn()\n";

  TEST_ERRORS_1(src,
    "receiver type is not a subtype of target type")
}

TEST_F(RecoverTest, CanReturnBox_TrnAutoRecovery)
{
  const char* src =
    "class A\n"
    "class Extract\n"
    "  var a: A trn = A\n"
    "  fun ref extract_box(): A box =>\n"
    "    a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let good = recover trn Extract end\n"
    "    let a_box: A box = good.extract_box()\n";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantWriteBox_TrnAutoRecovery)
{
  const char* src =
    "class A\n"
    "class Store\n"
    "  var _a: A box = A\n"
    "  fun ref store(a: A box) =>\n"
    "    _a = a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let dest: Store trn = recover trn Store end\n"
    "    let a_box: A box = A\n"
    "    dest.store(a_box)\n";

  TEST_ERRORS_1(src,
    "receiver type is not a subtype of target type")
}

TEST_F(RecoverTest, CantWriteTrnAlias_TrnAutoRecovery)
{
  const char* src =
    "class A\n"
    "class Store\n"
    "  var _a: A box = A\n"
    "  fun ref store(a: A box) =>\n"
    "    _a = a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let dest: Store trn = recover trn Store end\n"
    "    let a_trn: A trn = A\n"
    "    dest.store(a_trn)\n";

  TEST_ERRORS_1(src,
    "receiver type is not a subtype of target type")
}

TEST_F(RecoverTest, CanWriteTrn_TrnAutoRecovery)
{
  const char* src =
    "class A\n"
    "class Store\n"
    "  var _a: A box = A\n"
    "  fun ref store(a: A box) =>\n"
    "    _a = a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let dest: Store trn = recover trn Store end\n"
    "    let a_trn: A trn = A\n"
    "    dest.store(consume a_trn)\n";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, LetIso_CtorAutoRecovery)
{
  const char* src =
    "class A\n"
    "  new ref create() =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a_iso: A iso = A\n";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, VarIso_CtorAutoRecovery)
{
  const char* src =
    "class A\n"
    "  new ref create() =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var a_iso: A iso = A\n";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, LetTrn_CtorAutoRecovery)
{
  const char* src =
    "class A\n"
    "  new ref create() =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var a_trn: A trn = A\n";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, LetVal_RefCtorAutoRecovery)
{
  const char* src =
    "class A\n"
    "  new ref create() =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var a_val: A val = A\n";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, LetVal_BoxCtorAutoRecovery)
{
  const char* src =
    "class A\n"
    "  new box create() =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var a_val: A val = A\n";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, LetIso_ArgsCtorAutoRecovery)
{
  const char* src =
    "class A\n"
    "  new ref create(s: String box) =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: String val = \"\"\n"
    "    let a_iso: A iso = A(s)\n";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, LetTrn_ArgsCtorAutoRecovery)
{
  const char* src =
    "class A\n"
    "  new ref create(s: String box) =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: String val = \"\"\n"
    "    let a_trn: A trn = A(s)\n";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, LetVal_ArgsCtorAutoRecovery)
{
  const char* src =
    "class A\n"
    "  new ref create(s: String box) =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: String val = \"\"\n"
    "    let a_val: A val = A(s)\n";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantAutoRecover_CtorArgWithNonSendableArg)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: String ref = String\n"
    "    Bar.take_foo(Foo.from_str(s))\n"

    "class Foo\n"
    "  new from_u8(v: U8) =>\n"
    "    None\n"
    "  new from_str(s: String ref) =>\n"
    "    None\n"

    "primitive Bar\n"
    "  fun take_foo(foo: Foo iso) =>\n"
    "    None\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(RecoverTest, CantAutoRecover_CtorAssignmentWithNonSendableArg)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: String ref = String\n"
    "    let bar: Foo iso = Foo.from_str(s)\n"

    "class Foo\n"
    "  new from_u8(v: U8) =>\n"
    "    None\n"
    "  new from_str(s: String ref) =>\n"
    "    None\n"

    "primitive Bar\n"
    "  fun take_foo(foo: Foo iso) =>\n"
    "    None\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

// Issue #4459 - generic field with #any in recover
TEST_F(RecoverTest, CantRecover_GenericFieldAny)
{
  const char* src =
    "class Foo[T]\n"
    "  let _t: T\n"
    "  new create(t': T) => _t = consume t'\n"
    "  fun box get(): T^ =>\n"
    "    recover _t end\n";

  TEST_ERRORS_1(src,
    "can't access non-sendable field of non-sendable object inside of a "
    "recover expression");
}

// Issue #4459 - generic field with #read in recover
TEST_F(RecoverTest, CantRecover_GenericFieldRead)
{
  const char* src =
    "class Foo[T: Any #read]\n"
    "  let _t: T\n"
    "  new create(t': T) => _t = consume t'\n"
    "  fun box get(): T^ =>\n"
    "    recover _t end\n";

  TEST_ERRORS_1(src,
    "can't access non-sendable field of non-sendable object inside of a "
    "recover expression");
}

// Issue #4459 - generic field with #alias in recover
TEST_F(RecoverTest, CantRecover_GenericFieldAlias)
{
  const char* src =
    "class Foo[T: Any #alias]\n"
    "  let _t: T\n"
    "  new create(t': T) => _t = consume t'\n"
    "  fun box get(): T^ =>\n"
    "    recover _t end\n";

  TEST_ERRORS_1(src,
    "can't access non-sendable field of non-sendable object inside of a "
    "recover expression");
}

// Issue #4459 - generic field with #send in recover: field access is allowed
// (all instantiations of #send are sendable) even though the recovery
// expression itself may not fully type-check for unrelated reasons.
TEST_F(RecoverTest, CanRecover_GenericFieldSend)
{
  const char* src =
    "class Foo[T: Any #send]\n"
    "  let _t: T\n"
    "  new create(t': T) => _t = consume t'\n"
    "  fun box check(): None =>\n"
    "    recover\n"
    "      _t\n"
    "      None\n"
    "    end\n";

  TEST_COMPILE(src);
}

// Issue #4459 - generic field with #share in recover should compile
TEST_F(RecoverTest, CanRecover_GenericFieldShare)
{
  const char* src =
    "class Foo[T: Any #share]\n"
    "  let _t: T\n"
    "  new create(t': T) => _t = consume t'\n"
    "  fun box get(): T^ =>\n"
    "    recover _t end\n";

  TEST_COMPILE(src);
}

// Regression guard: concrete val field in recover still works
TEST_F(RecoverTest, CanRecover_ConcreteValField)
{
  const char* src =
    "class Inner\n"
    "class Foo\n"
    "  let _t: Inner val\n"
    "  new create() => _t = Inner\n"
    "  fun box get(): Inner val =>\n"
    "    recover _t end\n";

  TEST_COMPILE(src);
}

// Regression guard: concrete box field in recover still rejected
TEST_F(RecoverTest, CantRecover_ConcreteBoxField)
{
  const char* src =
    "class Inner\n"
    "class Foo\n"
    "  let _t: Inner box\n"
    "  new create(t': Inner box) => _t = t'\n"
    "  fun box get(): Inner val =>\n"
    "    recover val _t end\n";

  TEST_ERRORS_1(src,
    "can't access non-sendable field of non-sendable object inside of a "
    "recover expression");
}

TEST_F(RecoverTest, CantAutoRecover_CtorParamToComplexTypeWithNonSendableArg)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let bar: (Foo iso | String ref) = Foo.from_u8(123)\n"

    "class Foo\n"
    "  new from_u8(v: U8) =>\n"
    "    None\n"
    "  new from_str(s: String ref) =>\n"
    "    None\n"

    "primitive Bar\n"
    "  fun take_foo(foo: Foo iso) =>\n"
    "    None\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

// A viewpoint is sendable, or safe to move into an iso, trn or val, only when
// every capability it can give is. See ponylang/ponyc#7413.

TEST_F(RecoverTest, CantRecover_BoxViewOfAnyTypeParam)
{
  // box->A is A box when A is ref, which isn't sendable.
  const char* src =
    "class P\n"
    "  fun box f[A: Any #any](x: box->A): Array[box->A] val =>\n"
    "    recover val\n"
    "      let a = Array[box->A]\n"
    "      a.push(x)\n"
    "      a\n"
    "    end\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(RecoverTest, CantRecover_BoxViewOfAliasTypeParam)
{
  // box->A is A box when A is ref.
  const char* src =
    "class P\n"
    "  fun box f[A: Any #alias](x: box->A): Array[box->A] val =>\n"
    "    recover val\n"
    "      let a = Array[box->A]\n"
    "      a.push(x)\n"
    "      a\n"
    "    end\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(RecoverTest, CantRecover_NestedBoxViewOfAnyTypeParam)
{
  // box->box->A is A box when A is ref.
  const char* src =
    "class P\n"
    "  fun box f[A: Any #any](x: box->box->A): Array[box->box->A] val =>\n"
    "    recover val\n"
    "      let a = Array[box->box->A]\n"
    "      a.push(x)\n"
    "      a\n"
    "    end\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(RecoverTest, CanRecover_EphemeralTrnViewOfBoxTypeParam)
{
  // (consume foo).x is trn^->A. A's capability is box, and trn^ viewing box
  // gives val.
  const char* src =
    "class Foo[A: Any box]\n"
    "  var x: A\n"
    "  new create(x': A) => x = x'\n"

    "primitive P\n"
    "  fun f[A: Any box](foo: Foo[A] trn) =>\n"
    "    let y = (consume foo).x\n"
    "    let z = recover val y end\n";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanRecover_BoxViewOfShareTypeParam)
{
  // box->A is A val or A tag when A is val or tag.
  const char* src =
    "class P\n"
    "  fun box f[A: Any #share](x: box->A): Array[box->A] val =>\n"
    "    recover val\n"
    "      let a = Array[box->A]\n"
    "      a.push(x)\n"
    "      a\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanRecover_ValViewOfAnyTypeParam)
{
  // val->A is val or tag whatever A is.
  const char* src =
    "class P\n"
    "  fun box f[A: Any #any](x: val->A): Array[val->A] val =>\n"
    "    recover val\n"
    "      let a = Array[val->A]\n"
    "      a.push(x)\n"
    "      a\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantAutoRecover_BoxViewArg)
{
  // y is X box when the receiver is ref, so pushing it onto an iso array
  // doesn't auto-recover.
  const char* src =
    "class X\n"
    "class C\n"
    "  fun box leak(y: this->X box): Array[X box] iso^ =>\n"
    "    let a = recover iso Array[X box] end\n"
    "    a.push(y)\n"
    "    consume a\n";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(RecoverTest, CantAutoRecover_BoxViewOfAnyTypeParamArg)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any #any](x: box->A): Array[box->A] iso^ =>\n"
    "    let a = recover iso Array[box->A] end\n"
    "    a.push(x)\n"
    "    consume a\n";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(RecoverTest, CantAutoRecover_CtorBoxViewOfAnyTypeParamArg)
{
  // Holder[A](x) stays ref, because x can be A box.
  const char* src =
    "class Holder[A: Any #any]\n"
    "  let x: box->A\n"
    "  new create(x': box->A) => x = x'\n"

    "primitive P\n"
    "  fun f[A: Any #any](x: box->A): Holder[A] val =>\n"
    "    let h: Holder[A] val = Holder[A](x)\n"
    "    h\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CantRecover_FieldOfBoxReceiverOfAnyTypeParam)
{
  // foo.x is box->A, which is A box when A is ref.
  const char* src =
    "class Foo[A: Any #any]\n"
    "  var x: A\n"
    "  new create(x': A) => x = consume x'\n"

    "primitive P\n"
    "  fun f[A: Any #any](foo: Foo[A] box): Array[box->A] val =>\n"
    "    let y = foo.x\n"
    "    recover val\n"
    "      let a = Array[box->A]\n"
    "      a.push(y)\n"
    "      a\n"
    "    end\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(RecoverTest, CantWrite_BoxViewIntoIsoField)
{
  // y is X box when stash is called on a ref.
  const char* src =
    "class X\n"
    "class Holder\n"
    "  var f: (X box | None) = None\n"
    "class C\n"
    "  fun box stash(y: this->X box, h: Holder iso): Holder iso^ =>\n"
    "    h.f = y\n"
    "    consume h\n";

  TEST_ERRORS_1(src, "not safe to write right side to left side");
}

TEST_F(RecoverTest, CantWrite_BoxViewOfAnyTypeParamIntoIsoField)
{
  const char* src =
    "class Holder[A: Any #any]\n"
    "  var x: (box->A | None) = None\n"
    "primitive P\n"
    "  fun f[A: Any #any](h: Holder[A] iso, y: box->A) =>\n"
    "    h.x = y\n";

  TEST_ERRORS_1(src, "not safe to write right side to left side");
}

TEST_F(RecoverTest, CantAutoRecover_BoxViewOfAnyTypeParamResult)
{
  // h.get() is A box when A is ref, an alias into the iso.
  const char* src =
    "class Holder[A: Any #any]\n"
    "  var x: A\n"
    "  new create(x': A) => x = consume x'\n"
    "  fun box get(): box->A => x\n"
    "primitive P\n"
    "  fun f[A: Any #any](h: Holder[A] iso) =>\n"
    "    let y = h.get()\n";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

// An aliased type recovers by its alias's capability. In a tuple, a kept
// element that can be ref or box can't sit beside a lifted element, and only
// one element can lift to iso or trn. See ponylang/ponyc#7318,
// ponylang/ponyc#7333 and ponylang/ponyc#7346.

TEST_F(RecoverTest, CantRecover_AliasedTrnToIso)
{
  // trn! is box, so b can be the val v.
  const char* src =
    "class Foo\n"
    "  fun apply(v: String val): String iso^ =>\n"
    "    recover iso\n"
    "      let b: String trn! = v\n"
    "      b\n"
    "    end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_AliasedTrnToRef)
{
  const char* src =
    "class Foo\n"
    "  fun apply(v: String val): String ref =>\n"
    "    recover ref\n"
    "      let b: String trn! = v\n"
    "      b\n"
    "    end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

TEST_F(RecoverTest, CanRecover_AliasedTrnToVal)
{
  const char* src =
    "class Foo\n"
    "  fun apply(v: String val): String val =>\n"
    "    recover\n"
    "      let b: String trn! = v\n"
    "      b\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanRecover_TupleWithAliasedTrnBesideValLift)
{
  // trn! is box, so both elements lift to val.
  const char* src =
    "class C\n"
    "class D\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun ok(): (C val, D val) =>\n"
    "    recover\n"
    "      let t: C trn = C\n"
    "      let b: C trn! = t\n"
    "      let d: D box = D\n"
    "      (b, d)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantRecover_AliasedIsoToIso)
{
  // iso! is tag.
  const char* src =
    "primitive Foo\n"
    "  fun apply(v: String val) =>\n"
    "    let y = recover iso\n"
    "      let b: String iso! = v\n"
    "      b\n"
    "    end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

TEST_F(RecoverTest, CanRecover_AliasedIsoToTag)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(v: String val): String tag =>\n"
    "    recover tag\n"
    "      let b: String iso! = v\n"
    "      b\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanRecover_AliasedAnyKeepsItsType)
{
  const char* src =
    "primitive P\n"
    "  fun ok[T: Any #any](make_t: {(): T^} val): T! =>\n"
    "    recover\n"
    "      let t: T = make_t()\n"
    "      let a: T! = t\n"
    "      a\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanRecover_AliasedSendKeepsItsType)
{
  const char* src =
    "primitive P\n"
    "  fun ok[T: Any #send](make_t: {(): T^} val): T! =>\n"
    "    recover\n"
    "      let t: T = make_t()\n"
    "      let a: T! = t\n"
    "      a\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanRecover_TupleWithTwoAliasElements)
{
  // Nothing is lifted, so keeping both elements as they are is safe.
  const char* src =
    "primitive P\n"
    "  fun ok[T: Any #any](make_t: {(): T^} val): (T!, T!) =>\n"
    "    recover\n"
    "      let t: T = make_t()\n"
    "      let a: T! = t\n"
    "      (a, a)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanRecover_TupleWithAliasElementBesideValElement)
{
  // v is already val, so nothing is lifted.
  const char* src =
    "primitive P\n"
    "  fun ok[T: Any #any](v: String val, make_t: {(): T^} val) =>\n"
    "    let y = recover\n"
    "      let t: T = make_t()\n"
    "      let a: T! = t\n"
    "      (v, a)\n"
    "    end";

  TEST_COMPILE(src);
}

static const char* const wrapper_src =
  "class Wrapper[T: Any #any]\n"
  "  var inner: T!\n"
  "  new ref create(t: T!) => inner = t\n";

TEST_F(RecoverTest, CantRecover_TupleWithAliasElementAfterValLift)
{
  // a can be ref, and w, lifted to val, holds it.
  std::string src = std::string(wrapper_src) +
    "primitive P\n"
    "  fun bad[T: Any #any](make_t: {(): T^} val) =>\n"
    "    let y = recover\n"
    "      let t: T = make_t()\n"
    "      let a: T! = t\n"
    "      let w: Wrapper[T] box = Wrapper[T](a)\n"
    "      (w, a)\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_TupleWithAliasElementBeforeValLift)
{
  std::string src = std::string(wrapper_src) +
    "primitive P\n"
    "  fun bad[T: Any #any](make_t: {(): T^} val) =>\n"
    "    let y = recover\n"
    "      let t: T = make_t()\n"
    "      let a: T! = t\n"
    "      let w: Wrapper[T] box = Wrapper[T](a)\n"
    "      (a, w)\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_TupleWithAliasElementAfterIsoLift)
{
  std::string src = std::string(wrapper_src) +
    "primitive P\n"
    "  fun bad[T: Any #any](make_t: {(): T^} val) =>\n"
    "    let y = recover\n"
    "      let t: T = make_t()\n"
    "      let a: T! = t\n"
    "      let w: Wrapper[T] ref = Wrapper[T](a)\n"
    "      (w, a)\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_TupleWithAliasElementBeforeIsoLift)
{
  std::string src = std::string(wrapper_src) +
    "primitive P\n"
    "  fun bad[T: Any #any](make_t: {(): T^} val) =>\n"
    "    let y = recover\n"
    "      let t: T = make_t()\n"
    "      let a: T! = t\n"
    "      let w: Wrapper[T] ref = Wrapper[T](a)\n"
    "      (a, w)\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_TupleWithAnyElementBesideLift)
{
  // An unaliased T is #any.
  std::string src = std::string(wrapper_src) +
    "primitive P\n"
    "  fun bad[T: Any #any](make_t: {(): T^} val) =>\n"
    "    let y = recover\n"
    "      let t: T = make_t()\n"
    "      let w: Wrapper[T] box = Wrapper[T](t)\n"
    "      (w, consume t)\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

static const char* const viewpoint_src =
  "class Box[T: Any #any]\n"
  "  var f: T\n"
  "  new create(t: T) => f = consume t\n";

TEST_F(RecoverTest, CanRecover_TupleWithSendableViewpointBesideLift)
{
  // v.f is val->T, which is sendable, so it doesn't count against the lifted
  // C.
  std::string src = std::string(viewpoint_src) +
    "class C\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun ok[T: Any #any](v: Box[T] val) =>\n"
    "    let y = recover (v.f, C) end";

  TEST_COMPILE(src.c_str());
}

TEST_F(RecoverTest, CanRecover_TupleWithSendableViewpointOfReadBesideLift)
{
  // The right side T lifts to val, but v.f is val->T, which is sendable.
  std::string src = std::string(viewpoint_src) +
    "class C\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun ok[T: Any #read](v: Box[T] val) =>\n"
    "    let y = recover (v.f, C) end";

  TEST_COMPILE(src.c_str());
}

TEST_F(RecoverTest, CantRecover_TupleWithReadableViewpointBeforeIsoLift)
{
  // bb.f is box->T, a view of the object that w, lifted to iso, holds.
  std::string src = std::string(viewpoint_src) + wrapper_src +
    "primitive P\n"
    "  fun bad[T: Any #any](make_t: {(): T^} val) =>\n"
    "    let y = recover\n"
    "      let b: Box[T] ref = Box[T](make_t())\n"
    "      let w: Wrapper[T] ref = Wrapper[T](b.f)\n"
    "      let bb: Box[T] box = b\n"
    "      (bb.f, w)\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_TupleWithReadableViewpointAfterIsoLift)
{
  std::string src = std::string(viewpoint_src) + wrapper_src +
    "primitive P\n"
    "  fun bad[T: Any #any](make_t: {(): T^} val) =>\n"
    "    let y = recover\n"
    "      let b: Box[T] ref = Box[T](make_t())\n"
    "      let w: Wrapper[T] ref = Wrapper[T](b.f)\n"
    "      let bb: Box[T] box = b\n"
    "      (w, bb.f)\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_TupleWithTrnElementBesideTrnLift)
{
  // a.f stays trn, and a, lifted to trn, holds it.
  const char* src =
    "class D\n"
    "class A\n"
    "  var f: D trn = recover trn D end\n"
    "primitive P\n"
    "  fun bad(): (A trn, D trn) =>\n"
    "    recover trn\n"
    "      let a: A ref = A\n"
    "      (a, a.f)\n"
    "    end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

// Inside recover, a non-sendable tuple element or chain result of an outer
// local, parameter or this is tag as a value and, as a receiver, gets the
// outer reference's method call check. See ponylang/ponyc#7317 and
// ponylang/ponyc#7349.

static const char* const outer_src =
  "class C\n"
  "  var n: U8 = 0\n"
  "  new ref mk() => None\n"
  "  fun size(): U8 => 3\n"
  "  fun tag id(): U8 => 4\n"
  "  fun g[T: Any val](): U8 => 5\n"
  "  fun ref grow(x: C ref) => None\n";

TEST_F(RecoverTest, CantRecover_OuterTupleElement)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(t: (C ref, U8)): C val =>\n"
    "    recover val t._1 end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_OuterLocalTupleElement)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(): C val =>\n"
    "    let t: (C ref, U8) = (C.mk(), 1)\n"
    "    recover val t._1 end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_OuterNestedTupleElement)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(t: ((C ref, U8), U8)): C val =>\n"
    "    recover val t._1._1 end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_OuterTupleElementFromEnclosingRecover)
{
  // t belongs to the enclosing recover, not the inner one.
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(): C val =>\n"
    "    recover val\n"
    "      let t: (C ref, U8) = (C.mk(), 1)\n"
    "      let v: C val = recover val t._1 end\n"
    "      v\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CanRecover_InnerTupleElement)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(): C iso =>\n"
    "    recover iso\n"
    "      let t = ((C.mk(), U8(1)), U8(2))\n"
    "      t._1._1\n"
    "    end";

  TEST_COMPILE(src.c_str());
}

TEST_F(RecoverTest, CanRecover_SendableOuterTupleElement)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(t: (C ref, U8)): U8 =>\n"
    "    recover val t._2 end";

  TEST_COMPILE(src.c_str());
}

TEST_F(RecoverTest, CanAccess_OuterTupleElementMethodWithSendableSignature)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(t: (C ref, U8)): U8 =>\n"
    "    recover val t._1.size() end";

  TEST_COMPILE(src.c_str());
}

TEST_F(RecoverTest, CantRecover_OuterChainResult)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(c: C ref): C val =>\n"
    "    recover val c.>size() end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_ThisChainResult)
{
  std::string src = std::string(outer_src) +
    "  fun ref h(): C val =>\n"
    "    recover val this.>size() end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_OuterChainResultOfAStatedUnion)
{
  // `c` is a value of `C box`, and the result has the type that is stated.
  for(const char* chain : {"c.>f()", "(c.>f())", "c.>f().>f()",
    "if true then c.>f() else c.>f() end"})
  {
    std::string src = std::string("class C\n"
      "  fun f() => None\n"
      "primitive P\n"
      "  fun g(c: (C ref | C box)): C val =>\n"
      "    recover val ") + chain + " end";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
  }
}

TEST_F(RecoverTest, CantAccess_ChainOnAStatedUnionWithNonSendableArg)
{
  // A `D` keeps the X that the `recover` gives as an X val.
  const char* src =
    "class X\n"
    "class C\n"
    "  fun box set(x: X ref) => None\n"
    "class D\n"
    "  var x: X ref = X\n"
    "  fun ref set(x': X ref) => x = x'\n"
    "primitive P\n"
    "  fun g(c: (C ref | C box | D ref)): X val =>\n"
    "    recover val let y: X ref = X; c.>set(y); y end";

  TEST_ERRORS_1(src,
    "can't call method on non-sendable object inside of a recover expression");
}

TEST_F(RecoverTest, CantRecover_OuterTupleElementChainResult)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(t: (C ref, U8)): C val =>\n"
    "    recover val t._1.>size() end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_OuterChainOfChainResult)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(c: C ref): C val =>\n"
    "    recover val c.>size().>size() end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CanAccess_OuterChainOfChainDiscarded)
{
  // The first chain result is a receiver, so it keeps its type.
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(c: C ref) =>\n"
    "    recover val c.>size().>size(); U8(0) end";

  TEST_COMPILE(src.c_str());
}

TEST_F(RecoverTest, CantAccess_MethodOnOuterChainResultWithNonSendableArg)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(c: C ref) =>\n"
    "    recover val c.>size().grow(C.mk()); U8(0) end";

  TEST_ERRORS_1(src.c_str(),
    "can't call method on non-sendable object inside of a recover expression");
}

TEST_F(RecoverTest, CanRecover_InnerChainResult)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(): C iso =>\n"
    "    recover iso\n"
    "      let c = C.mk()\n"
    "      c.>size()\n"
    "    end";

  TEST_COMPILE(src.c_str());
}

TEST_F(RecoverTest, CanRecover_SendableOuterChainResult)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(c: C val): C val =>\n"
    "    recover val c.>size() end";

  TEST_COMPILE(src.c_str());
}

TEST_F(RecoverTest, CantRecover_OuterLocalChainResultToIso)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f() =>\n"
    "    let c: C ref = C.mk()\n"
    "    let y: C iso = recover iso c.>size() end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_OuterTagMethodChainResult)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(c: C ref): C val =>\n"
    "    recover val c.>id() end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_OuterGenericMethodChainResult)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(c: C ref): C val =>\n"
    "    recover val c.>g[U8]() end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_ThisBehaviourChainResult)
{
  const char* src =
    "actor A\n"
    "  be b() => None\n"
    "  fun ref f(): A val =>\n"
    "    recover val this.>b() end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_ThisGenericBehaviourChainResult)
{
  const char* src =
    "actor A\n"
    "  be b[T: Any val]() => None\n"
    "  fun ref f(): A val =>\n"
    "    recover val this.>b[U8]() end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_ThisDefaultedGenericBehaviourChainResult)
{
  const char* src =
    "actor A\n"
    "  be b[T: Any val = U8]() => None\n"
    "  fun ref f(): A val =>\n"
    "    recover val this.>b() end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

TEST_F(RecoverTest, CanAccess_InnerChainResultMethodWithNonSendableArg)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(): C iso =>\n"
    "    recover iso\n"
    "      let t = (C.mk(), U8(1))\n"
    "      t._1.>size().grow(C.mk())\n"
    "      t._1\n"
    "    end";

  TEST_COMPILE(src.c_str());
}

TEST_F(RecoverTest, CantAccess_MethodOnOuterTupleElementWithNonSendableArg)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(t: (C ref, U8)) =>\n"
    "    recover val t._1.grow(C.mk()); U8(0) end";

  TEST_ERRORS_1(src.c_str(),
    "can't call method on non-sendable object inside of a recover expression");
}

TEST_F(RecoverTest, CantRecover_ParenthesisedOuterTupleElement)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(t: (C ref, U8)): C val =>\n"
    "    recover val (t)._1 end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CantRecover_ParenthesisedOuterChainResult)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(c: C ref): C val =>\n"
    "    recover val (c).>size() end";

  TEST_ERRORS_1(src.c_str(), "can't recover to this capability");
}

TEST_F(RecoverTest, CanAccess_SendableFieldOfOuterTupleElement)
{
  std::string src = std::string(outer_src) +
    "primitive P\n"
    "  fun f(t: (C ref, U8)): U8 =>\n"
    "    recover val t._1.n end";

  TEST_COMPILE(src.c_str());
}

// Parentheses around the receiver of a field read don't change what a recover
// expression allows. See ponylang/ponyc#7532.

#define PAREN_CLASSES \
  "class Inner\n" \
  "  var n: I32 = 1\n" \
  "class C\n" \
  "  let i: I32 = 0\n" \
  "  var s: String = \"s\"\n" \
  "  var r: Inner ref = Inner\n" \
  "  embed e: Inner = Inner\n" \
  "  new create() => None\n" \
  "  fun box get(): I32 => i\n" \
  "  fun ref m() => None\n" \
  "  fun ref rr(): Inner ref => r\n"

#define PAREN_ACCEPT_TEST(name, method) \
  TEST_F(RecoverTest, CanAccess_FieldThroughParenthesised##name) \
  { \
    const char* src = PAREN_CLASSES method; \
    TEST_COMPILE(src); \
  }

PAREN_ACCEPT_TEST(This,
  "  fun box f(): I32 => recover val (this).i end")

PAREN_ACCEPT_TEST(Parameter,
  "  fun box f(x: C box): I32 => recover val (x).i end")

PAREN_ACCEPT_TEST(Local,
  "  fun box f(): I32 =>\n"
  "    let l: C box = this\n"
  "    recover val (l).i end")

PAREN_ACCEPT_TEST(NestedParentheses,
  "  fun box f(x: C box): I32 => recover val ((x)).i end")

PAREN_ACCEPT_TEST(RefParameter,
  "  fun box f(x: C ref): String => recover val (x).s end")

PAREN_ACCEPT_TEST(LocalOfTheRecover,
  "  fun box f(): Inner iso^ =>\n"
  "    recover let l: C ref = C; let k: Inner ref = (l).r; Inner end")

PAREN_ACCEPT_TEST(ViewpointParameter,
  "  fun box f(x: this->C ref): String => recover val (x).s end")

PAREN_ACCEPT_TEST(ChainResult,
  "  fun box f(x: C ref): String => recover val (x.>m()).s end")

PAREN_ACCEPT_TEST(TupleElement,
  "  fun box f(t: (C ref, I32)): String => recover val (t._1).s end")

PAREN_ACCEPT_TEST(Tuple,
  "  fun box f(t: (C ref, I32)): String => recover val (t)._1.s end")

PAREN_ACCEPT_TEST(NestedTuple,
  "  fun box f(t: ((C ref, I32), I32)): String =>\n"
  "    recover val ((t)._1)._1.s end")

PAREN_ACCEPT_TEST(TupleElementOfAParenthesisedTuple,
  "  fun box f(t: (C ref, I32)): I32 => recover val (t)._2 end")

PAREN_ACCEPT_TEST(TupleAlias,
  "  fun box f(t: Pair): String => recover val (t)._1.s end\n"
  "type Pair is (C ref, I32)")

PAREN_ACCEPT_TEST(ClassAlias,
  "  fun box f(x: Alias ref): String => recover val (x).s end\n"
  "type Alias is C")

PAREN_ACCEPT_TEST(TypeParameter,
  "  fun box f[A: C ref](x: A): String => recover val (x).s end")

PAREN_ACCEPT_TEST(TypeParameterWithACapabilitySet,
  "  fun box f[A: C #read](x: A): String => recover val (x).s end")

PAREN_ACCEPT_TEST(TypeParameterConstrainedByATypeParameter,
  "  fun box f[A: C ref, B: A](x: B): String => recover val (x).s end")

PAREN_ACCEPT_TEST(AliasOfATypeParameter,
  "  fun box f[A: C ref](x: Id[A]): String => recover val (x).s end\n"
  "type Id[X] is X")

PAREN_ACCEPT_TEST(AliasOfAViewpoint,
  "  fun box f[A: C #read](x: View[A]): String => recover val (x).s end\n"
  "type View[X: C #read] is X->C ref")

PAREN_ACCEPT_TEST(UnionOfTwoCapabilities,
  "  fun box f(x: (C ref | C box)): String => recover val (x).s end")

PAREN_ACCEPT_TEST(GenericClass,
  "  fun box f(x: Box[String] box): String => recover val (x).a end\n"
  "class Box[A: Any val]\n"
  "  let a: A\n"
  "  new create(a': A) => a = a'")

// The same as without parentheses: the call is allowed because its result is
// sendable.
TEST_F(RecoverTest, CanCall_MethodOnAnElementOfAParenthesisedTuple)
{
  const char* src =
    PAREN_CLASSES
    "  fun box f(t: (C ref, I32)): I32 => recover val (t)._1.get() end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantCall_UnsafeMethodOnAnElementOfAParenthesisedTuple)
{
  const char* src =
    PAREN_CLASSES
    "  fun box f(t: (C ref, I32)): Inner val => recover val (t)._1.rr() end";

  TEST_ERRORS_1(src,
    "can't call method on non-sendable object inside of a recover expression");
}

// The call to `t` passes a value for `a`. Checking that call mustn't check the
// default value of `a`, because the call is inside that default value.
TEST_F(RecoverTest, CanCall_TagMethodThroughParenthesisedLocalInItsOwnDefault)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun tag t(a: I32 = (let l: C ref = C; recover val (l).t(1) end))\n"
    "    : I32\n"
    "  =>\n"
    "    a";

  // The default arguments are checked after the expr pass.
  DO(test_compile(src, "verify"));
}

// A local of the recover expression isn't restricted, so its fields can be
// assigned too.
PAREN_ACCEPT_TEST(LocalOfTheRecoverToAssign,
  "  fun box f(): C iso^ =>\n"
  "    recover\n"
  "      let l: C ref = C\n"
  "      (l).r = Inner\n"
  "      ((l).r).n = 2\n"
  "      (l.e).n = 2\n"
  "      l\n"
  "    end")

#define PAREN_SAME_ERROR_TEST(name, bare, parenthesised, error) \
  TEST_F(RecoverTest, CantAccess_##name##_Bare) \
  { \
    const char* src = PAREN_CLASSES bare; \
    TEST_ERRORS_1(src, error); \
  } \
  TEST_F(RecoverTest, CantAccess_##name##_Parenthesised) \
  { \
    const char* src = PAREN_CLASSES parenthesised; \
    TEST_ERRORS_1(src, error); \
  }

PAREN_SAME_ERROR_TEST(NonSendableFieldOfOuterReceiver,
  "  fun box f(x: C box): Inner val => recover val x.r end",
  "  fun box f(x: C box): Inner val => recover val (x).r end",
  "can't access non-sendable field of non-sendable object")

PAREN_SAME_ERROR_TEST(NonSendableEmbedFieldOfOuterReceiver,
  "  fun box f(x: C box): I32 => recover val x.e.n end",
  "  fun box f(x: C box): I32 => recover val (x).e.n end",
  "can't access non-sendable field of non-sendable object")

// A tag is sendable, so it is never restricted: both spellings fail in the
// field read itself.
PAREN_SAME_ERROR_TEST(FieldOfATagReceiver,
  "  fun box f(x: C tag): I32 => recover val x.i end",
  "  fun box f(x: C tag): I32 => recover val (x).i end",
  "can't read a field through C tag")

PAREN_SAME_ERROR_TEST(NonSendableFieldOfOuterViewpointReceiver,
  "  fun box f(x: this->C ref): Inner val => recover val x.r end",
  "  fun box f(x: this->C ref): Inner val => recover val (x).r end",
  "can't access non-sendable field of non-sendable object")

PAREN_SAME_ERROR_TEST(NonSendableFieldOfOuterThis,
  "  fun box f(): Inner val => recover val this.r end",
  "  fun box f(): Inner val => recover val (this).r end",
  "can't access non-sendable field of non-sendable object")

PAREN_SAME_ERROR_TEST(NonSendableFieldOfOuterVarLocal,
  "  fun ref f(): Inner val =>\n"
  "    var l: C ref = this\n"
  "    recover val l.r end",
  "  fun ref f(): Inner val =>\n"
  "    var l: C ref = this\n"
  "    recover val (l).r end",
  "can't access non-sendable field of non-sendable object")

PAREN_SAME_ERROR_TEST(NonSendableFieldOfOuterChainResult,
  "  fun box f(x: C ref): Inner val => recover val x.>m().r end",
  "  fun box f(x: C ref): Inner val => recover val (x.>m()).r end",
  "can't access non-sendable field of non-sendable object")

PAREN_SAME_ERROR_TEST(NonSendableFieldOfOuterTupleElement,
  "  fun box f(t: (C ref, I32)): Inner val => recover val t._1.r end",
  "  fun box f(t: (C ref, I32)): Inner val => recover val (t._1).r end",
  "can't access non-sendable field of non-sendable object")

TEST_F(RecoverTest, CantAccess_NonSendableFieldOfOuterTuple_Parenthesised)
{
  const char* src =
    PAREN_CLASSES
    "  fun box f(t: (C ref, I32)): Inner val => recover val (t)._1.r end";

  TEST_ERRORS_1(src, "can't access non-sendable field of non-sendable object");
}

PAREN_SAME_ERROR_TEST(NonSendableElementOfOuterTupleAlias,
  "  fun box f(t: Pair): C val => recover val t._1 end\n"
  "type Pair is (C ref, I32)",
  "  fun box f(t: Pair): C val => recover val (t)._1 end\n"
  "type Pair is (C ref, I32)",
  "can't recover to this capability")

PAREN_SAME_ERROR_TEST(NonSendableElementOfOuterNestedTuple,
  "  fun box f(t: ((C ref, I32), I32)): C val =>\n"
  "    recover val t._1._1 end",
  "  fun box f(t: ((C ref, I32), I32)): C val =>\n"
  "    recover val ((t)._1)._1 end",
  "can't recover to this capability")

PAREN_SAME_ERROR_TEST(NonSendableFieldOfOuterClassAlias,
  "  fun box f(x: Alias ref): Inner val => recover val x.r end\n"
  "type Alias is C",
  "  fun box f(x: Alias ref): Inner val => recover val (x).r end\n"
  "type Alias is C",
  "can't access non-sendable field of non-sendable object")

PAREN_SAME_ERROR_TEST(NonSendableFieldOfOuterChainedTypeParameter,
  "  fun box f[A: C ref, B: A](x: B): Inner val => recover val x.r end",
  "  fun box f[A: C ref, B: A](x: B): Inner val => recover val (x).r end",
  "can't access non-sendable field of non-sendable object")

PAREN_SAME_ERROR_TEST(NonSendableFieldOfOuterAliasOfATypeParameter,
  "  fun box f[A: C ref](x: Id[A]): Inner val => recover val x.r end\n"
  "type Id[X] is X",
  "  fun box f[A: C ref](x: Id[A]): Inner val => recover val (x).r end\n"
  "type Id[X] is X",
  "can't access non-sendable field of non-sendable object")

PAREN_SAME_ERROR_TEST(NonSendableFieldOfOuterTypeParameter,
  "  fun box f[A: C ref](x: A): Inner val => recover val x.r end",
  "  fun box f[A: C ref](x: A): Inner val => recover val (x).r end",
  "can't access non-sendable field of non-sendable object")

PAREN_SAME_ERROR_TEST(NonSendableFieldThroughALocalOfAnOuterRecover,
  "  fun box f(): Inner iso^ =>\n"
  "    recover let l: C ref = C; recover l.r end end",
  "  fun box f(): Inner iso^ =>\n"
  "    recover let l: C ref = C; recover (l).r end end",
  "can't access non-sendable field of non-sendable object")

TEST_F(RecoverTest, CantAssign_FieldThroughParenthesisedThis)
{
  const char* src =
    PAREN_CLASSES
    "  fun ref f(): None => recover (this).s = \"t\"; None end";

  TEST_ERRORS_2(src,
    "can't assign to field of non-sendable object inside of a recover "
    "expression",
    "left side must be something that can be assigned to");
}

TEST_F(RecoverTest, CantAssign_FieldThroughParenthesisedTuple)
{
  const char* src =
    PAREN_CLASSES
    "  fun ref f(t: (C ref, I32)): None =>\n"
    "    recover (t)._1.s = \"t\"; None end";

  TEST_ERRORS_2(src,
    "can't assign to field of non-sendable object inside of a recover "
    "expression",
    "left side must be something that can be assigned to");
}

TEST_F(RecoverTest, CantCall_MethodThroughParenthesisedThis)
{
  const char* src =
    PAREN_CLASSES
    "  fun ref f(): Inner val => recover val (this).rr() end";

  TEST_ERRORS_1(src,
    "can't call method on non-sendable object inside of a recover expression");
}

TEST_F(RecoverTest, CanCall_MethodThroughParenthesisedLocal)
{
  const char* src =
    PAREN_CLASSES
    "  fun ref f(): I32 =>\n"
    "    let l: C ref = this\n"
    "    recover val (l).get() end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanCall_MethodThroughParenthesisedClassAlias)
{
  const char* src =
    PAREN_CLASSES
    "  fun box f(x: Alias ref): I32 => recover val (x).get() end\n"
    "type Alias is C";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanCall_MethodThroughParenthesisedChainedTypeParameter)
{
  const char* src =
    PAREN_CLASSES
    "  fun box f[A: C ref, B: A](x: B): I32 => recover val (x).get() end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanCall_MethodThroughParenthesisedAliasOfATypeParameter)
{
  const char* src =
    PAREN_CLASSES
    "  fun box f[A: C ref](x: Id[A]): I32 => recover val (x).get() end\n"
    "type Id[X] is X";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantAssign_FieldThroughParenthesisedLocal)
{
  const char* src =
    PAREN_CLASSES
    "  fun ref f(): None =>\n"
    "    let l: C ref = this\n"
    "    recover (l).s = \"t\"; None end";

  TEST_ERRORS_2(src,
    "can't assign to field of non-sendable object inside of a recover "
    "expression",
    "left side must be something that can be assigned to");
}

TEST_F(RecoverTest, CantAssign_FieldThroughParenthesisedChainResult)
{
  const char* src =
    PAREN_CLASSES
    "  fun ref f(x: C ref): None => recover (x.>m()).s = \"t\"; None end";

  TEST_ERRORS_2(src,
    "can't assign to field of non-sendable object inside of a recover "
    "expression",
    "left side must be something that can be assigned to");
}

TEST_F(RecoverTest, CantAssign_FieldThroughParenthesisedTupleElement)
{
  const char* src =
    PAREN_CLASSES
    "  fun ref f(t: (C ref, I32)): None =>\n"
    "    recover (t._1).s = \"t\"; None end";

  TEST_ERRORS_2(src,
    "can't assign to field of non-sendable object inside of a recover "
    "expression",
    "left side must be something that can be assigned to");
}

TEST_F(RecoverTest, CanCall_MethodThroughParenthesisedTypeParameter)
{
  const char* src =
    PAREN_CLASSES
    "  fun box f[A: C ref](x: A): I32 => recover val (x).get() end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantCall_MethodThroughParenthesisedChainResult)
{
  const char* src =
    PAREN_CLASSES
    "  fun box f(x: C ref): Inner val => recover val (x.>m()).rr() end";

  TEST_ERRORS_1(src,
    "can't call method on non-sendable object inside of a recover expression");
}

TEST_F(RecoverTest, CanChain_MethodThroughParenthesisedTupleElement)
{
  const char* src =
    PAREN_CLASSES
    "  fun box f(t: (C ref, I32)): None =>\n"
    "    recover (t._1).>m(); None end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantRecover_ChainResultOfAnElementOfAParenthesisedTuple)
{
  const char* src =
    PAREN_CLASSES
    "  fun box f(t: (C ref, I32)): C iso^ =>\n"
    "    recover iso (t)._1.>m() end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

TEST_F(RecoverTest, CantAssign_FieldThroughParenthesisedParameter)
{
  const char* src =
    PAREN_CLASSES
    "  fun ref f(x: C ref): None => recover (x).s = \"t\"; None end";

  TEST_ERRORS_2(src,
    "can't assign to field of non-sendable object inside of a recover "
    "expression",
    "left side must be something that can be assigned to");
}

TEST_F(RecoverTest, CantAccess_FieldThroughASequenceOfTwo)
{
  const char* src =
    PAREN_CLASSES
    "  fun box f(x: C box): I32 => recover val (x; x).i end";

  TEST_ERRORS_1(src, "can't read a field through C tag");
}

TEST_F(RecoverTest, CanCall_MethodThroughParenthesisedParameter)
{
  const char* src =
    PAREN_CLASSES
    "  fun box f(x: C ref): I32 => recover val (x).get() end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanAccess_FieldOfAChainOnAParenthesisedParameter)
{
  const char* src =
    "class C\n"
    "  let i: U8 = 0\n"
    "  fun ref m() => None\n"
    "primitive P\n"
    "  fun f(x: C ref): U8 => recover val (x).>m().i end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanUpdate_AParenthesisedParameter)
{
  const char* src =
    "class C\n"
    "  fun ref update(i: U8, value: U8) => None\n"
    "primitive P\n"
    "  fun f(x: C ref) => recover (x)(0) = 1; None end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantChain_MethodThroughParenthesisedThis)
{
  const char* src =
    PAREN_CLASSES
    "  fun ref f(): C iso^ => recover iso (this).>m() end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

// A program with `body` inside a recover expression. The recover makes `c`,
// `q` and `nest`. The parameters are outside it.
static std::string recover_with(const char* body)
{
  return std::string(
    "class C\n"
    "  var n: U8 = 0\n"
    "  var r: D ref = D\n"
    "  var i: D iso = recover D end\n"
    "  var t: (D ref, U8) = (D, 1)\n"
    "  new ref mk() => None\n"
    "  fun ref grow(x: C ref) => None\n"
    "  fun box num(x: U8): U8 => x\n"

    "class D\n"
    "  var n: U8 = 0\n"
    "  new ref create() => None\n"
    "  fun ref add(x: C ref) => None\n"

    "primitive P\n"
    "  fun same(x: C ref): C ref => x\n"
    "  fun f(p: C ref, pi: C iso, pt: (C ref, U8), pti: (C iso, U8))\n"
    "    : C iso^\n"
    "  =>\n"
    "    var v: C ref = p\n"
    "    var vt: (C ref, U8) = pt\n"
    "    recover iso\n"
    "      let c = C.mk()\n"
    "      let q = (C.mk(), U8(1))\n"
    "      let nest = ((C.mk(), U8(1)), U8(2))\n"
    "      ") + body + "\n"
    "      C.mk()\n"
    "    end";
}

TEST_F(RecoverTest, CanUse_NonSendableValueFromInside)
{
  const char* bodies[] =
  {
    // A tuple element.
    "q._1.n = 1",
    "let z = q._1.r",
    "q._1.grow(c)",
    "nest._1._1.n = 1; nest._1._1.grow(c)",
    // A field.
    "c.r.n = 1",
    "c.r.add(c)",
    "c.t._1.n = 1; c.t._1.add(c)",
    "(c.r).add(c)",
    // The result of a chain.
    "c.>grow(c).n = 1",
    "let z = c.>grow(c).r",
    "c.>grow(c).r.add(c)",
    // Any other expression.
    "C.mk().n = 1",
    "let z = C.mk().r",
    "P.same(c).n = 1; P.same(c).r.add(c)",
    "(if true then c else q._1 end).n = 1",
    "(if true then c else q._1 end).r.add(c)",
    // The target reads a field from outside, but isn't one.
    "P.same(if p.n == 0 then c else q._1 end).n = p.n",
    // A recover inside the recover has its own values.
    "recover iso\n"
    "        let d = C.mk()\n"
    "        d.r.add(d)\n"
    "        (d, U8(1))._1.grow(d)\n"
    "        (d, U8(1))._1.n = 1\n"
    "        d\n"
    "      end"
  };

  for(const char* body : bodies)
  {
    SCOPED_TRACE(body);
    TEST_COMPILE(recover_with(body).c_str());
  }
}

TEST_F(RecoverTest, CanAssign_FieldOfSendableObjectFromOutside)
{
  const char* bodies[] =
  {
    "pi.n = 1",
    "p.i.n = 1",
    "pti._1.n = 1",
    "let z: D ref = (pi.i = recover D end); z.add(c)",
    // A var from outside.
    "v.i.n = 1",
    "P.same(if v.n == 0 then c else q._1 end).n = v.n"
  };

  for(const char* body : bodies)
  {
    SCOPED_TRACE(body);
    TEST_COMPILE(recover_with(body).c_str());
  }
}

// In each of these, the receiver is from outside the recover expression, or
// from outside the inner one if there are two.
#define CANT_CALL_OUTER(name, body) \
  TEST_F(RecoverTest, CantCall_WithNonSendableArgOnOuter##name) \
  { \
    TEST_ERRORS_1(recover_with(body).c_str(), \
      "can't call method on non-sendable object inside of a recover " \
      "expression"); \
  }

CANT_CALL_OUTER(TupleElement, "pt._1.grow(c)")
CANT_CALL_OUTER(TupleElementChain, "pt._1.>num(1).grow(c)")
CANT_CALL_OUTER(LocalOfOuterRecover,
  "recover iso c.grow(C.mk()); C.mk() end")
CANT_CALL_OUTER(TupleElementOfOuterRecover,
  "recover iso q._1.grow(C.mk()); C.mk() end")
CANT_CALL_OUTER(ChainOfOuterRecover,
  "recover iso c.>num(1).grow(C.mk()); C.mk() end")

// An iso object is sendable, but it can't take a non-sendable argument.
#define CANT_CALL_OUTER_ISO(name, body) \
  TEST_F(RecoverTest, CantCall_WithNonSendableArgOnOuter##name) \
  { \
    TEST_ERRORS_1(recover_with(body).c_str(), \
      "receiver type is not a subtype of target type"); \
  }

CANT_CALL_OUTER_ISO(Iso, "pi.grow(c)")
CANT_CALL_OUTER_ISO(IsoTupleElement, "pti._1.grow(c)")
CANT_CALL_OUTER_ISO(IsoField, "p.i.add(c)")
CANT_CALL_OUTER_ISO(IsoFieldOfOuterRecover,
  "recover iso c.i.add(C.mk()); C.mk() end")

#define CANT_READ_OUTER(name, body) \
  TEST_F(RecoverTest, CantRead_NonSendableFieldOfOuter##name) \
  { \
    TEST_ERRORS_1(recover_with(body).c_str(), \
      "can't access non-sendable field of non-sendable object inside of a " \
      "recover expression"); \
  }

CANT_READ_OUTER(TupleElement, "let z = pt._1.r")
CANT_READ_OUTER(Chain, "let z = p.>num(1).r")
CANT_READ_OUTER(FieldOfTupleElement, "let z = pt._1.r.n")
CANT_READ_OUTER(LocalOfOuterRecover,
  "recover iso let z = c.r; C.mk() end")
CANT_READ_OUTER(TupleElementOfOuterRecover,
  "recover iso let z = q._1.r; C.mk() end")

#define CANT_ASSIGN_OUTER(name, body) \
  TEST_F(RecoverTest, CantAssign_FieldOfOuter##name) \
  { \
    TEST_ERRORS_2(recover_with(body).c_str(), \
      "can't assign to field of non-sendable object inside of a recover " \
      "expression", \
      "left side must be something that can be assigned to"); \
  }

CANT_ASSIGN_OUTER(TupleElement, "pt._1.n = 1")
CANT_ASSIGN_OUTER(Chain, "p.>num(1).n = 1")
CANT_ASSIGN_OUTER(Var, "v.n = 1")
CANT_ASSIGN_OUTER(InTuple, "(p.n, c.n) = (1, 2)")
CANT_ASSIGN_OUTER(LocalOfOuterRecover, "recover iso c.n = 1; C.mk() end")
CANT_ASSIGN_OUTER(TupleElementOfOuterRecover,
  "recover iso q._1.n = 1; C.mk() end")

#define CANT_ASSIGN_OUTER_VAR(name, body) \
  TEST_F(RecoverTest, CantAssign_OuterVar##name) \
  { \
    TEST_ERRORS_2(recover_with(body).c_str(), \
      "can't access a non-sendable local defined outside of a recover " \
      "expression from within that recover expression", \
      "left side must be something that can be assigned to"); \
  }

CANT_ASSIGN_OUTER_VAR(Alone, "v = c")
CANT_ASSIGN_OUTER_VAR(InParentheses, "(v) = c")
CANT_ASSIGN_OUTER_VAR(InTuple, "(v, let z: U8) = (c, 1)")

TEST_F(RecoverTest, CantAssign_TupleElementOfOuterVar)
{
  TEST_ERRORS_1(recover_with("vt._1 = c").c_str(),
    "can't assign to an element of a tuple");
}

TEST_F(RecoverTest, CantUse_OldRefFieldOfOuterIsoAsRef)
{
  TEST_ERRORS_1(recover_with("let z: D ref = (pi.r = recover D end)").c_str(),
    "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CanAssign_FieldOfIsoThis)
{
  const char* src =
    "class C\n"
    "  var n: U8 = 0\n"
    "  fun iso f() =>\n"
    "    recover this.n = 1; n = 2; None end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantAssign_FieldOfRefThis)
{
  const char* src =
    "class C\n"
    "  var n: U8 = 0\n"
    "  fun ref f() =>\n"
    "    recover this.n = 1; None end";

  TEST_ERRORS_2(src,
    "can't assign to field of non-sendable object inside of a recover "
    "expression",
    "left side must be something that can be assigned to");
}

TEST_F(RecoverTest, CanAssign_FieldOfIsoFieldOfObjectLiteral)
{
  const char* src =
    "class C\n"
    "  var n: U8 = 0\n"
    "primitive P\n"
    "  fun f(): Any =>\n"
    "    object\n"
    "      let k: C iso = recover C end\n"
    "      let m: C iso = recover k.n = 1; C end\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_SequenceAssignVal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    let v: Array[U8] val = (String.create(); a)";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_SequenceAssignIso)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    let i: Array[U8] iso = (String.create(); a)";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_SequenceAssignTrn)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    let t: Array[U8] trn = (String.create(); a)";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_SequenceArgVal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    take_val((String.create(); a))\n"
    "  fun take_val(v: Array[U8] val) => None";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_SequenceArgIso)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    take_iso((String.create(); a))\n"
    "  fun take_iso(i: Array[U8] iso) => None";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_SequenceArgTrn)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    take_trn((String.create(); a))\n"
    "  fun take_trn(t: Array[U8] trn) => None";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_TryAssign)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    let v: Array[U8] val = try String.create(); error else a end";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_TryArg)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    take_val(try String.create(); error else a end)\n"
    "  fun take_val(v: Array[U8] val) => None";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(RecoverTest, CanAutoRecover_TryBothBranchesCtor)
{
  const char* src =
    "class Foo\n"
    "  new create() => None\n"
    "  new partial_create() ? => error\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let v: Foo val = try Foo.partial_create()? else Foo.create() end";

  TEST_COMPILE_IR(src);
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_IfAssign)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    let v: Array[U8] val = if (String.create(); true) then a else a end";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_IfArg)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    take_val(if (String.create(); true) then a else a end)\n"
    "  fun take_val(v: Array[U8] val) => None";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_MatchAssign)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    let v: Array[U8] val =\n"
    "      match String.create() | let s: String box => a end";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_MatchArg)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    take_val(match String.create() | let s: String box => a end)\n"
    "  fun take_val(v: Array[U8] val) => None";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_WhileAssign)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    let v: Array[U8] val = while (String.create(); false) do a else a end";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_RepeatAssign)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    let v: Array[U8] val =\n"
    "      repeat String.create(); break a until true end";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_TupleElemAssign)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    let v: Array[U8] val = (String.create(), a)._2";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_TupleElemArg)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    take_val((String.create(), a)._2)\n"
    "  fun take_val(v: Array[U8] val) => None";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_FieldReadOnCtor)
{
  const char* src =
    "class Inner\n"
    "class Holder\n"
    "  let inner: Inner ref = Inner\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let v: Inner val = Holder.create().inner";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_DestructiveFieldAssignOnCtor)
{
  const char* src =
    "class Inner\n"
    "class Holder\n"
    "  var f: Inner ref = Inner\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let v: Inner val = (Holder.create().f = Inner)";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_AsExprAssign)
{
  const char* src =
    "primitive Cast\n"
    "  fun f(u: (Array[U8] ref | None)): Array[U8] val ? =>\n"
    "    let v: Array[U8] val = (String.create(); u) as Array[U8] ref\n"
    "    v";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CantAutoRecover_NonCtor_SequenceStartingWithObjectLiteral)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    let v: Array[U8] val = (object let x: U8 = 1 end; a)";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CanAutoRecover_SequenceEndingWithCtor)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    let v: Array[U8] val = (a; Array[U8].create())";

  TEST_COMPILE_IR(src);
}

TEST_F(RecoverTest, CantAutoRecover_DirectCtor_ObjectLiteralNonSendableCapture)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    let o: Any iso = object\n"
    "      let f: Array[U8] ref = a\n"
    "    end";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CantAutoRecover_DirectCtor_LambdaNonSendableCapture)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    let f: {(): None} iso =\n"
    "      {()(x: Array[U8] ref = a): None => None} ref";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CantAutoRecover_DirectCtor_NamedArgNonSendable)
{
  const char* src =
    "class Foo\n"
    "  new from_str(s: String ref) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: String ref = String\n"
    "    let f: Foo iso = Foo.from_str(where s = s)";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CanAutoRecover_DirectCtor_ParenthesisedAssignAndArg)
{
  const char* src =
    "class Foo\n"
    "  new ref create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i1: Foo iso = (Foo.create())\n"
    "    let i2: Foo iso = ((Foo.create()))\n"
    "    let t: Foo trn = (Foo.create())\n"
    "    let v: Foo val = (Foo.create())\n"
    "    take_iso((Foo.create()))\n"
    "    take_trn(((Foo.create())))\n"
    "    take_val((Foo.create()))\n"
    "  fun take_iso(x: Foo iso) => None\n"
    "  fun take_trn(x: Foo trn) => None\n"
    "  fun take_val(x: Foo val) => None";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanAutoRecover_DirectCtor_GenericAndNamedArgs)
{
  const char* src =
    "class Foo\n"
    "  new from_u8[A](x: A) => None\n"
    "  new from_val(v: U8) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let g1: Foo iso = Foo.from_u8[U8](1)\n"
    "    let g2: Foo iso = (Foo.from_u8[U8](1))\n"
    "    let n1: Foo iso = Foo.from_val(where v = 1)\n"
    "    take_iso(Foo.from_u8[U8](1))\n"
    "    take_iso(Foo.from_val(where v = 1))\n"
    "  fun take_iso(x: Foo iso) => None";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanAutoRecover_DirectCtor_ObjectLiteralAndLambda)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o: Any iso = (object\n"
    "      let a: U8 = 1\n"
    "      let b: U8 = a + 1\n"
    "    end)\n"
    "    let l1: {(): U8} iso = {()(x: U8 = 1, y: U8 = x + 1): U8 => y} ref\n"
    "    let l2: {(): U8} iso = {()(_: U8 = 1): U8 => 1} ref\n"
    "    take_any((object\n"
    "      let a: U8 = 1\n"
    "      let b: U8 = a + 1\n"
    "    end))\n"
    "    take_fn({()(x: U8 = 1, y: U8 = x + 1): U8 => y} ref)\n"
    "    take_fn({()(_: U8 = 1): U8 => 1} ref)\n"
    "  fun take_any(x: Any iso) => None\n"
    "  fun take_fn(f: {(): U8} iso) => None";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, CanAutoRecover_MethodResultAndReturn)
{
  const char* src =
    "class Foo\n"
    "  new create() => None\n"
    "  new from_u8(x: U8) => None\n"
    "primitive Maker\n"
    "  fun make_val(): Foo val => Foo\n"
    "  fun make_iso(): Foo iso^ => Foo\n"
    "  fun make_iso_non_eph(): Foo iso => Foo\n"
    "  fun make_trn(): Foo trn^ => Foo\n"
    "  fun make_seq(): Foo iso^ =>\n"
    "    let x: U8 = 1\n"
    "    Foo.from_u8(x)\n"
    "  fun early_return(c: Bool): Foo val =>\n"
    "    if c then return Foo end\n"
    "    let f: Foo val = Foo\n"
    "    f\n"
    "  fun early_return_branch(c: Bool, d: Bool): Foo iso^ =>\n"
    "    if c then return (if d then Foo else Foo.from_u8(1) end) end\n"
    "    Foo\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Foo val = Maker.make_val()\n"
    "    let b: Foo iso = Maker.make_iso()\n"
    "    let b2: Foo tag = Maker.make_iso_non_eph()\n"
    "    let c: Foo trn = Maker.make_trn()\n"
    "    let d: Foo iso = Maker.make_seq()\n"
    "    let e: Foo val = Maker.early_return(true)\n"
    "    let f: Foo iso = Maker.early_return_branch(true, false)";

  TEST_COMPILE_IR(src);
}

TEST_F(RecoverTest, CantAutoRecover_MethodResultNonSendableOrNonRecoverable)
{
  const char* src1 =
    "class Foo\n"
    "  new from_ref(a: Array[U8] ref) => None\n"
    "primitive Maker\n"
    "  fun make(a: Array[U8] ref): Foo val => Foo.from_ref(a)";

  TEST_ERRORS_1(src1, "function body isn't the result type");

  TearDown();
  SetUp();

  const char* src2 =
    "class Foo\n"
    "  new from_ref(a: Array[U8] ref) => None\n"
    "primitive Maker\n"
    "  fun make(c: Bool, a: Array[U8] ref): Foo val =>\n"
    "    if c then return Foo.from_ref(a) end\n"
    "    recover val Foo.from_ref([1]) end";

  TEST_ERRORS_1(src2, "returned value isn't the return type");

  TearDown();
  SetUp();

  const char* src3 =
    "class Foo\n"
    "  new val create() => None\n"
    "primitive Maker\n"
    "  fun make(): Foo iso => Foo";

  TEST_ERRORS_1(src3, "function body isn't the result type");

  TearDown();
  SetUp();

  const char* src4 =
    "class Foo\n"
    "  new tag create() => None\n"
    "primitive Maker\n"
    "  fun make(): Foo val => Foo";

  TEST_ERRORS_1(src4, "function body isn't the result type");
}

TEST_F(RecoverTest, CanAutoRecover_DefaultArguments)
{
  const char* src =
    "class Foo\n"
    "  new create() => None\n"
    "  new from_u8(x: U8) => None\n"
    "trait T\n"
    "  fun take(x: Foo val = Foo,\n"
    "    y: Foo iso = if true then Foo else Foo end)\n"
    "class C is T\n"
    "  fun take(x: Foo val = Foo,\n"
    "    y: Foo iso = if true then Foo else Foo.from_u8(1) end)\n"
    "  =>\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C = C\n"
    "    c.take()\n"
    "    let t: T = c\n"
    "    t.take()";

  TEST_COMPILE_IR(src);
}

TEST_F(RecoverTest, CantAutoRecover_DefaultArgumentNonSendable)
{
  const char* src =
    "class Foo\n"
    "  new from_ref(a: Array[U8] ref) => None\n"
    "class C\n"
    "  fun take(x: Foo val = Foo.from_ref(Array[U8])) => None";

  TEST_ERRORS_1(src,
    "default argument is not a subtype of the parameter type");
}

TEST_F(RecoverTest, CantAutoRecover_PartialApplicationArgument)
{
  // Constructor recovery does not apply to partial-application arguments,
  // directly or in control-flow branches (#9013, #9021, #8191).
  const char* src1 =
    "class Foo\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    this~take(Foo)()\n"
    "  fun take(x: Foo val) => None";

  TEST_ERRORS_1(src1, "argument not assignable to parameter");

  TearDown();
  SetUp();

  const char* src2 =
    "class Foo\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    this~take(if true then Foo else Foo end)()\n"
    "  fun take(x: Foo val) => None";

  TEST_ERRORS_1(src2, "argument not assignable to parameter");

  TearDown();
  SetUp();

  const char* src3 =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pointer[U8] val = Pointer[U8]\n"
    "    this~take(if true then Pointer[U8] else p end)()\n"
    "  fun take(x: Pointer[U8] val) => None";

  TEST_ERRORS_1(src3, "can't be a member of a union");
}

TEST_F(RecoverTest, CantAutoRecover_FfiArgument)
{
  // Constructor recovery does not apply to FFI call arguments, directly or
  // in control-flow branches (#8816, #8191).
  const char* src1 =
    "use @take_foo[None](x: Foo val)\n"
    "class Foo\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @take_foo(Foo)";

  TEST_ERRORS_1(src1, "argument not assignable to parameter");

  TearDown();
  SetUp();

  const char* src2 =
    "use @take_foo[None](x: Foo val)\n"
    "class Foo\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @take_foo(if true then Foo else Foo end)";

  TEST_ERRORS_1(src2, "argument not assignable to parameter");

  TearDown();
  SetUp();

  const char* src3 =
    "use @take_ptr[None](p: Pointer[U8] val)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pointer[U8] val = Pointer[U8]\n"
    "    @take_ptr(if true then Pointer[U8] else p end)";

  TEST_ERRORS_1(src3, "can't be a member of a union");

  TearDown();
  SetUp();

  const char* src4 =
    "use @take_void[None](p: Pointer[None] val)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @take_void(if true then Pointer[U8] else Pointer[I32] end)";

  TEST_ERRORS_1(src4, "can't be a member of a union");
}

TEST_F(RecoverTest, CanAutoRecover_ControlFlowBranches)
{
  const char* src =
    "class Foo\n"
    "  new create() => None\n"
    "  new from_u8(x: U8) => None\n"
    "  new partial_create() ? => error\n"
    "class Disposable\n"
    "  new ref create() => None\n"
    "  fun dispose() => None\n"
    "class Holder\n"
    "  var f: Foo val = Foo\n"
    "  new ref create() => None\n"
    "  fun ref update(i: USize, value: Foo val) => f = value\n"
    "primitive Branches\n"
    "  fun if_elseif(c1: Bool, c2: Bool, existing: Foo val): Foo val =>\n"
    "    if c1 then Foo\n"
    "    elseif c2 then existing\n"
    "    else Foo.from_u8(1)\n"
    "    end\n"
    "  fun if_jump(c: Bool): Foo iso^ ? =>\n"
    "    if c then Foo else error end\n"
    "  fun ifdef_branch(): Foo val =>\n"
    "    ifdef debug then Foo else Foo.from_u8(1) end\n"
    "  fun match_exhaustive(c: Bool): Foo iso^ =>\n"
    "    match c\n"
    "    | true => Foo\n"
    "    | false => Foo.from_u8(1)\n"
    "    end\n"
    "  fun match_else(n: U8, existing: Foo val): Foo val =>\n"
    "    match n\n"
    "    | 0 => Foo\n"
    "    | 1 => existing\n"
    "    else Foo.from_u8(n)\n"
    "    end\n"
    "  fun try_branch(): Foo val =>\n"
    "    try Foo.partial_create()? else Foo end\n"
    "  fun try_no_check_branch(): Foo iso^ =>\n"
    "    try Foo then None end\n"
    "  fun with_branch(): Foo val =>\n"
    "    with d = Disposable do Foo end\n"
    "  fun while_break(c: Bool): Foo iso^ =>\n"
    "    while c do break Foo else Foo end\n"
    "  fun while_fallthrough(c: Bool): Foo val =>\n"
    "    while c do Foo else Foo end\n"
    "  fun while_cond_break(c: Bool): Foo val =>\n"
    "    while if c then break Foo else false end do Foo else Foo end\n"
    "  fun while_jumping_body(c: Bool, d: Bool): Foo val ? =>\n"
    "    while c do\n"
    "      if d then break Foo else error end\n"
    "    else\n"
    "      Foo\n"
    "    end\n"
    "  fun while_nested(c: Bool, r: Foo ref): Foo val =>\n"
    "    while c do\n"
    "      while c do break r else break Foo end\n"
    "      break Foo\n"
    "    else\n"
    "      Foo\n"
    "    end\n"
    "  fun repeat_break(c: Bool): Foo iso^ =>\n"
    "    repeat if c then continue else break Foo end until c else Foo end\n"
    "  fun repeat_fallthrough(c: Bool): Foo val =>\n"
    "    repeat Foo until c end\n"
    "  fun repeat_cond_break(c: Bool): Foo val =>\n"
    "    repeat Foo until if c then break Foo else true end end\n"
    "  fun repeat_jumping_body(c: Bool, d: Bool): Foo val ? =>\n"
    "    repeat\n"
    "      if d then break Foo else error end\n"
    "    until c\n"
    "    end\n"
    "  fun repeat_unreached_cond_break(c: Bool, r: Foo ref): Foo val =>\n"
    "    repeat break Foo until (if c then break r else true end) end\n"
    "  fun take_iso(x: Foo iso) => None\n"
    "  fun write_field(h: Holder iso, c: Bool, existing: Foo val) =>\n"
    "    h.f = if c then Foo else existing end\n"
    "  fun call_arg(c: Bool) =>\n"
    "    take_iso(if c then Foo else Foo end)\n"
    "  fun captures_and_update(c: Bool) =>\n"
    "    let f1 = {()(x: Foo val = Foo): Foo val => x}\n"
    "    let f2 = {()(x: Foo val = if c then Foo else Foo end): Foo val => x}\n"
    "    let o = object\n"
    "      let a: Foo val = Foo\n"
    "      let b: Foo iso = if c then Foo else Foo end\n"
    "    end\n"
    "    let h = Holder\n"
    "    h(0) = Foo\n"
    "    h(0) = if c then Foo else Foo end\n"
    "    f1()\n"
    "    f2()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ex: Foo val = Foo\n"
    "    let r: Foo ref = Foo\n"
    "    let a: Foo val = if true then Foo else Foo end\n"
    "    let b: Foo iso = while false do break Foo else Foo end\n"
    "    Branches.if_elseif(true, false, ex)\n"
    "    try Branches.if_jump(true)? end\n"
    "    Branches.ifdef_branch()\n"
    "    Branches.match_exhaustive(true)\n"
    "    Branches.match_else(0, ex)\n"
    "    Branches.try_branch()\n"
    "    Branches.try_no_check_branch()\n"
    "    Branches.with_branch()\n"
    "    Branches.while_break(true)\n"
    "    Branches.while_fallthrough(false)\n"
    "    Branches.while_cond_break(true)\n"
    "    try Branches.while_jumping_body(true, true)? end\n"
    "    Branches.while_nested(false, r)\n"
    "    Branches.repeat_break(false)\n"
    "    Branches.repeat_fallthrough(true)\n"
    "    Branches.repeat_cond_break(true)\n"
    "    try Branches.repeat_jumping_body(true, true)? end\n"
    "    Branches.repeat_unreached_cond_break(true, r)\n"
    "    Branches.write_field(recover iso Holder end, true, ex)\n"
    "    Branches.call_arg(true)\n"
    "    Branches.captures_and_update(true)";

  TEST_COMPILE_IR(src);
}

TEST_F(RecoverTest, CanAutoRecover_StructBranchesUnderDeclaredTarget)
{
  const char* src =
    "class Key\n"
    "struct S\n"
    "  var v: U8\n"
    "  new create(v': U8 = 0) => v = v'\n"
    "class Disposable\n"
    "  new ref create() => None\n"
    "  fun dispose() => None\n"
    "class U1\n"
    "  fun take(p: Pointer[U8] val) => None\n"
    "class U2\n"
    "  fun take(p: Pointer[U8] val) => None\n"
    "class U3\n"
    "  fun take(s: S val) => None\n"
    "class U4\n"
    "  fun take(s: S val) => None\n"
    "interface I1\n"
    "  fun ref take(x: S box, a: U32)\n"
    "interface I2\n"
    "  fun box take(x: S box, b: U32)\n"
    "class BothBox\n"
    "  fun box take(x: S box, b: U32) => None\n"
    "interface I3\n"
    "  fun ref take(x: S val, a: U32)\n"
    "interface I4\n"
    "  fun box take(x: S val, b: U32)\n"
    "class BothVal\n"
    "  fun box take(x: S val, b: U32) => None\n"
    "class PtrHolder\n"
    "  var _p: Pointer[U8] val\n"
    "  var _x: U8\n"
    "  new ref create(c: Bool, existing: Pointer[U8] val) =>\n"
    "    _x = 0\n"
    "    _p = if c then _x = 1; Pointer[U8] else existing end\n"
    "  fun ref update(i: USize, value: Pointer[U8] val) => _p = value\n"
    "primitive MA\n"
    "primitive MB\n"
    "class StructInitHolder\n"
    "  var _x: U8\n"
    "  new ref create(z: (MA | MB), c: Bool, existing: S val) =>\n"
    "    this.take(match z | MA => _x = 1; U8(1) | MB => _x = 2; U8(2) end,\n"
    "      if c then S else existing end)\n"
    "  fun ref take(n: U8, v: S val) => None\n"
    "class StructInitGeneric\n"
    "  var _x: U8\n"
    "  new ref create(z: (MA | MB), c: Bool, existing: S val) =>\n"
    "    this.generic_take(\n"
    "      match z | MA => _x = 1; U8(1) | MB => _x = 2; U8(2) end,\n"
    "      if c then S else existing end)\n"
    "  fun ref generic_take[A](n: A, v: S val) => None\n"
    "class GStruct[A: Key #read]\n"
    "  fun if_in_iftype(c: Bool, y: A->S ref, s: S val): A->S ref =>\n"
    "    iftype A <: Key val then\n"
    "      if c then S(1) else s end\n"
    "    else\n"
    "      y\n"
    "    end\n"
    "primitive Use\n"
    "  fun ptr_if(c: Bool, p: Pointer[U8] val): Pointer[U8] val =>\n"
    "    if c then Pointer[U8] else p end\n"
    "  fun ptr_elseif(c1: Bool, c2: Bool,\n"
    "    p: Pointer[U8] val): Pointer[U8] val\n"
    "  =>\n"
    "    if c1 then Pointer[U8]\n"
    "    elseif c2 then p\n"
    "    else Pointer[U8]\n"
    "    end\n"
    "  fun ptr_match(c: Bool, p: Pointer[U8] val): Pointer[U8] val =>\n"
    "    match c\n"
    "    | true => Pointer[U8]\n"
    "    | false => p\n"
    "    end\n"
    "  fun struct_if(c: Bool, s: S val): S val =>\n"
    "    if c then S(1) else s end\n"
    "  fun struct_nested_non_union(c1: Bool, c2: Bool, s: S val): S val =>\n"
    "    if c1 then (if c2 then S(1) else S(2) end) else s end\n"
    "  fun struct_positions(c: Bool, s: S val): S val =>\n"
    "    if c then return (if c then S(1) else s end) end\n"
    "    let a: S val =\n"
    "      while c do break (if c then S(2) else s end) else s end\n"
    "    let b: S val =\n"
    "      repeat break (if c then S(3) else s end) until true end\n"
    "    let d: S val = try (if c then S(4) else s end) then None end\n"
    "    let e: S val = with x = Disposable do if c then S(5) else s end end\n"
    "    let f: S val = ifdef debug then S(6) else s end\n"
    "    let g: S val =\n"
    "      match c | true => if c then S(7) else s end else s end\n"
    "    let w_else: S val =\n"
    "      while c do s else if c then S(10) else s end end\n"
    "    let r_body: S val =\n"
    "      repeat if c then S(11) else s end until true end\n"
    "    let d_if: S val =\n"
    "      ifdef debug then if c then S(12) else s end else s end\n"
    "    take_named(where s = if c then S(8) else s end)\n"
    "    generic_take(U8(1), if c then S(9) else s end)\n"
    "    g\n"
    "  fun take_named(s: S val) => None\n"
    "  fun generic_take[A](x: A, s: S val) => None\n"
    "  fun bare_same_struct(b: @{(Pointer[None] val)}, c: Bool,\n"
    "    p: Pointer[U8] val)\n"
    "  =>\n"
    "    b(if c then Pointer[U8] else p end)\n"
    "    b(if c then Pointer[U8] else Pointer[U8] end)\n"
    "  fun union_receiver(u: (U1 | U2), c: Bool, p: Pointer[U8] val) =>\n"
    "    u.take(if c then Pointer[U8] else p end)\n"
    "  fun struct_union_receiver(u: (U3 | U4), c: Bool, s: S val) =>\n"
    "    u.take(if c then S else s end)\n"
    "  fun isect_named_box(u: (I1 trn & I2 trn), c: Bool, sr1: S ref,\n"
    "    sr2: S ref)\n"
    "  =>\n"
    "    u.take(if c then sr1 else sr2 end where b = 1)\n"
    "  fun isect_named_val(u: (I3 trn & I4 trn), c: Bool, s: S val) =>\n"
    "    u.take(if c then S else s end where b = 1)\n"
    "  fun take(p: Pointer[U8] val =\n"
    "    if true then Pointer[U8] else recover val Pointer[U8] end end)\n"
    "  =>\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pointer[U8] val = Pointer[U8]\n"
    "    let s: S val = S(2)\n"
    "    let a: Pointer[U8] val = if true then Pointer[U8] else p end\n"
    "    let b: Array[Pointer[U8] val] =\n"
    "      [as Pointer[U8] val: if true then Pointer[U8] else p end]\n"
    "    let b2: Array[Pointer[U8] val] =\n"
    "      [if true then Pointer[U8] else p end]\n"
    "    let cap =\n"
    "      {()(q: Pointer[U8] val = if true then Pointer[U8] else p end)\n"
    "        : Pointer[U8] val => q}\n"
    "    let ph = PtrHolder(true, p)\n"
    "    ph(0) = if true then Pointer[U8] else p end\n"
    "    StructInitHolder(MA, true, s)\n"
    "    StructInitGeneric(MA, true, s)\n"
    "    Use.ptr_if(true, p)\n"
    "    Use.ptr_elseif(false, true, p)\n"
    "    Use.ptr_match(true, p)\n"
    "    Use.struct_if(true, s)\n"
    "    Use.struct_nested_non_union(true, false, s)\n"
    "    Use.struct_positions(true, s)\n"
    "    GStruct[Key val].if_in_iftype(true, s, s)\n"
    "    Use.bare_same_struct(@{(q: Pointer[None] val) => None}, true, p)\n"
    "    Use.union_receiver(U1, true, p)\n"
    "    Use.struct_union_receiver(U3, true, s)\n"
    "    let sr = S(3)\n"
    "    Use.isect_named_box(BothBox, true, sr, sr)\n"
    "    Use.isect_named_val(BothVal, true, s)\n"
    "    Use.take()\n"
    "    Use.take(if true then Pointer[U8] else p end)\n"
    "    cap()";

  TEST_COMPILE_IR(src);
}

TEST_F(RecoverTest, CanAutoRecover_IftypeInOtherControlFlow)
{
  const char* bodies[] =
  {
    // In each kind of control flow.
    "if c then iftype A <: U8 then S else S end else S end",
    "if c then iftype A <: U8 then S else p end else p end",
    "if c then iftype A <: U8 then S else S end else p end",
    "if c then iftype A <: U8 then p else S end else S end",
    "ifdef debug then iftype A <: U8 then S else p end else p end",
    "match c | true => iftype A <: U8 then S else p end else p end",
    "try if d then error end; iftype A <: U8 then S else p end else p end",
    "with x = D do iftype A <: U8 then S else p end end",
    "while c do iftype A <: U8 then S else p end else p end",
    "repeat iftype A <: U8 then S else p end until c end",
    "while c do break iftype A <: U8 then S else p end else p end",
    "if c then\n"
    "      iftype A <: U8 then S elseif A <: U16 then p else S end\n"
    "    else\n"
    "      p\n"
    "    end",

    // In an else position.
    "if c then p else iftype A <: U8 then S else p end end",
    "try if d then error end; p else iftype A <: U8 then S else p end end",
    "match c | true => p else iftype A <: U8 then S else p end end",

    // A `break` value that leaves an iftype.
    "while c do iftype A <: U8 then break S else break p end else S end",

    // Nested.
    "if c then\n"
    "      iftype A <: U8 then iftype A <: U16 then S else p end else S end\n"
    "    else\n"
    "      p\n"
    "    end",
    "if c then\n"
    "      iftype A <: U8 then if d then S else p end else S end\n"
    "    else\n"
    "      p\n"
    "    end",
    "iftype A <: U8 then\n"
    "      if c then iftype A <: U16 then S else p end else p end\n"
    "    else\n"
    "      S\n"
    "    end",
    "if c then None; iftype A <: U8 then None; S else p end else p end",
    "if c then\n"
    "      iftype A <: U8 then\n"
    "        while d do iftype A <: U16 then break S else break p end else p end\n"
    "      else\n"
    "        p\n"
    "      end\n"
    "    else\n"
    "      p\n"
    "    end",

    // The constructor's argument fits only with the narrowing of the condition.
    "if c then iftype A <: U8 then S.from(a) else p end else p end"
  };

  for(const char* kind : {"class", "struct"})
  {
    for(const char* body : bodies)
    {
      SCOPED_TRACE(std::string(kind) + ": " + body);
      std::string src = std::string(kind) + " S\n"
        "  new create() => None\n"
        "  new from(x: U8) => None\n"
        "class D\n"
        "  new ref create() => None\n"
        "  fun dispose() => None\n"
        "primitive P[A: Any val]\n"
        "  fun f(c: Bool, d: Bool, p: S val, a: A): S val =>\n"
        "    " + std::string(body) + "\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P[U8].f(true, true, S, 1)\n"
        "    P[U16].f(true, true, S, 1)\n"
        "    P[String].f(true, true, S, \"\")";

      TEST_COMPILE_IR(src.c_str());
      TearDown();
      SetUp();
    }
  }
}

TEST_F(RecoverTest, CanAutoRecover_IftypeInOtherControlFlowDeclaredTypes)
{
  const char* src =
    "class Key\n"
    "class Foo\n"
    "  new create() => None\n"
    "class Box[T]\n"
    "  new create() => None\n"
    "class Holder[A]\n"
    "  var f: Foo val = Foo\n"
    "  fun ref set(c: Bool) =>\n"
    "    f = if c then iftype A <: U8 then Foo else Foo end else Foo end\n"
    "class val V\n"
    "  new ref create() => None\n"
    "struct SBox[T]\n"
    "  new create() => None\n"
    "primitive Structs[A: Any val]\n"
    // A sibling value names the narrowed A.
    "  fun f(p: SBox[A] val, c: Bool, d: Bool, e: Bool): SBox[A] val =>\n"
    "    if c then\n"
    "      iftype A <: (U8 | U16) then\n"
    "        if e then (if d then SBox[A] else p end) else p end\n"
    "      else\n"
    "        p\n"
    "      end\n"
    "    else\n"
    "      p\n"
    "    end\n"
    "class Direct[A: Key #read]\n"
    // An iftype around the `if` still narrows the declared type.
    "  fun f(c: Bool, y: A->Foo ref): A->Foo ref =>\n"
    "    iftype A <: Key val then\n"
    "      if c then\n"
    "        iftype A <: Key val then Foo else Foo end\n"
    "      else\n"
    "        Foo\n"
    "      end\n"
    "    else\n"
    "      y\n"
    "    end\n"
    "struct DS\n"
    "  new create() => None\n"
    "class DirectStruct[A: Key #read]\n"
    "  fun f(c: Bool, y: A->DS ref, s: DS val): A->DS ref =>\n"
    "    iftype A <: Key val then\n"
    "      if c then iftype A <: Key val then DS else s end else s end\n"
    "    else\n"
    "      y\n"
    "    end\n"
    "primitive P[A]\n"
    "  fun bare(g: @{(Foo val)}, c: Bool) =>\n"
    "    g(if c then iftype A <: U8 then Foo else Foo end else Foo end)\n"
    "  fun to_iso(c: Bool): Foo iso^ =>\n"
    "    if c then iftype A <: U8 then Foo else Foo end else Foo end\n"
    "  fun to_trn(c: Bool): Foo trn^ =>\n"
    "    if c then iftype A <: U8 then Foo else Foo end else Foo end\n"
    "  fun returned(c: Bool): Foo val =>\n"
    "    if c then\n"
    "      return if c then iftype A <: U8 then Foo else Foo end else Foo end\n"
    "    end\n"
    "    Foo\n"
    "  fun local(c: Bool) =>\n"
    "    let x: Foo val =\n"
    "      if c then iftype A <: U8 then Foo else Foo end else Foo end\n"
    "  fun take(x: Foo val =\n"
    "    if true then iftype A <: U8 then Foo else Foo end else Foo end)\n"
    "  =>\n"
    "    None\n"
    "  fun argument(c: Bool) =>\n"
    "    take(if c then iftype A <: U8 then Foo else Foo end else Foo end)\n"
    "    take(where x =\n"
    "      if c then iftype A <: U8 then Foo else Foo end else Foo end)\n"
    "  fun element(c: Bool): Array[Foo val] =>\n"
    "    [if c then iftype A <: U8 then Foo else Foo end else Foo end]\n"
    "  fun type_argument(c: Bool): Box[A] val =>\n"
    "    if c then iftype A <: U8 then Box[A] else Box[A] end else Box[A] end\n"
    "  fun struct_type_argument(c: Bool, p: SBox[A] val): SBox[A] val =>\n"
    "    if c then iftype A <: U8 then SBox[A] else SBox[A] end else p end\n"
    // A `break` value fits with the type that it has at its loop.
    "class Breaks[A: Any val]\n"
    "  fun narrowed_value(c: Bool, a: A): V val =>\n"
    "    while c do\n"
    "      iftype A <: V val then break a else break V end\n"
    "    else\n"
    "      V\n"
    "    end\n"
    "  fun recovered_type_argument(c: Bool, p: Box[A] val): Box[A] val =>\n"
    "    while c do iftype A <: V then break Box[A] else break p end\n"
    "    else p end\n"
    "  fun recovered(c: Bool, d: Bool, y: Foo val): Foo val =>\n"
    "    while c do\n"
    "      iftype A <: V then\n"
    "        break if d then y else Foo end\n"
    "      else\n"
    "        break Foo\n"
    "      end\n"
    "    else\n"
    "      Foo\n"
    "    end\n"
    // `Box[A]` is recovered with the type argument that it has at the loop.
    "primitive BreakBox[A: Key #read]\n"
    "  fun f(c: Bool): Box[A] val =>\n"
    "    while c do\n"
    "      iftype A <: Key box then break Box[A] else break Box[A] end\n"
    "    else\n"
    "      Box[A]\n"
    "    end\n"
    // An iftype around the loop still narrows the declared type.
    "class BreakTarget[A: Key #read, B: Any val]\n"
    "  fun f(c: Bool, y: A->Foo ref): A->Foo ref =>\n"
    "    iftype A <: Key val then\n"
    "      while c do\n"
    "        iftype B <: U8 then break Foo else break y end\n"
    "      else\n"
    "        Foo\n"
    "      end\n"
    "    else\n"
    "      y\n"
    "    end\n"
    "primitive Q[A: Any val]\n"
    "  fun narrowed_value(c: Bool, a: A): V val =>\n"
    "    if c then iftype A <: V val then a else V end else V end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: Foo val = Foo\n"
    "    Holder[U8].set(true)\n"
    "    Direct[Key val].f(true, y)\n"
    "    let ds: DS val = DS\n"
    "    DirectStruct[Key val].f(true, ds, ds)\n"
    "    P[U8].bare(@{(f: Foo val) => None}, true)\n"
    "    P[U8].to_iso(true)\n"
    "    P[U8].to_trn(true)\n"
    "    P[U8].returned(true)\n"
    "    P[U8].local(true)\n"
    "    P[U8].argument(true)\n"
    "    P[U8].take()\n"
    "    P[U8].element(true)\n"
    "    P[U8].type_argument(true)\n"
    "    P[String].type_argument(true)\n"
    "    P[U8].struct_type_argument(true, SBox[U8])\n"
    "    let v: V val = V\n"
    "    let b: SBox[U8] val = SBox[U8]\n"
    "    Structs[U8].f(b, true, true, true)\n"
    "    Q[V val].narrowed_value(true, v)\n"
    "    Breaks[V val].narrowed_value(true, v)\n"
    "    BreakBox[Key val].f(true)\n"
    "    BreakTarget[Key val, U8].f(true, y)\n"
    "    Breaks[V val].recovered_type_argument(true, Box[V val])\n"
    "    Breaks[U8].recovered(true, false, y)";

  TEST_COMPILE_IR(src);
}

TEST_F(RecoverTest, CanAutoRecover_IftypeInOtherControlFlowUnionCall)
{
  // The types that the members of the union take combine into a `val`.
  const char* args[] =
  {
    "if c then iftype A <: U8 then S else s end else s end",
    "iftype A <: (U8 | U16) then\n"
    "      if c then iftype A <: U8 then S else s end else s end\n"
    "    else\n"
    "      s\n"
    "    end"
  };

  for(const char* kind : {"class", "struct"})
  {
    for(const char* recv : {"(I1 | I2)", "(I2 | I1)"})
    {
      for(const char* arg : args)
      {
        SCOPED_TRACE(std::string(kind) + " " + recv + ": " + arg);
        std::string src = std::string(kind) + " S\n"
          "  new create() => None\n"
          "interface val I1\n"
          "  fun take(x: S val)\n"
          "interface val I2\n"
          "  fun take(x: S box)\n"
          "primitive T\n"
          "  fun take(x: S box) => None\n"
          "primitive P[A: Any val]\n"
          "  fun f(r: " + recv + ", s: S val, c: Bool) =>\n"
          "    r.take(" + arg + ")\n"
          "actor Main\n"
          "  new create(env: Env) =>\n"
          "    P[U8].f(T, S, true)\n"
          "    P[U32].f(T, S, true)";

        TEST_COMPILE_IR(src.c_str());
        TearDown();
        SetUp();
      }
    }
  }
}

TEST_F(RecoverTest, CantAutoRecover_IftypeInOtherControlFlow)
{
  const char* body_error = "function body isn't the result type";
  const char* struct_error = "a struct can't be a member of a union type";

  struct { const char* method; const char* error; } cases[] =
  {
    // Fits only with the narrowing of the iftype.
    {"fun f[A: Key #read](c: Bool, y: A->Foo ref): A->Foo ref =>\n"
      "    if c then iftype A <: Key val then Foo else y end else y end",
      body_error},
    {"fun f[A: Key #read](c: Bool, y: A->S ref): A->S ref =>\n"
      "    if c then iftype A <: Key val then S else y end else y end",
      struct_error},
    {"fun f[A](c: Bool): Box[U8] val =>\n"
      "    if c then iftype A <: U8 then Box[A] else Box[U8] end\n"
      "    else Box[U8] end",
      body_error},
    {"fun f[A](c: Bool): Box[A] val =>\n"
      "    if c then iftype A <: U8 then Box[U8] else Box[A] end\n"
      "    else Box[A] end",
      body_error},

    // The type outside the outermost enclosed iftype counts, also through
    // another control-flow expression.
    {"fun f[A: Any val](c: Bool, d: Bool, a: A, b: A): A =>\n"
      "    if c then\n"
      "      iftype A <: Key val then if d then a else b end else b end\n"
      "    else\n"
      "      b\n"
      "    end", body_error},
    {"fun f[A: Any val](c: Bool, d: Bool, a: A, b: A): A =>\n"
      "    if c then\n"
      "      iftype A <: Key val then\n"
      "        while d do return b else a end\n"
      "      else\n"
      "        b\n"
      "      end\n"
      "    else\n"
      "      b\n"
      "    end", body_error},

    {"fun f[A: Any val, B: Any val](c: Bool, d: Bool, a: A, b: A): A =>\n"
      "    if c then\n"
      "      iftype A <: Key val then\n"
      "        if d then iftype B <: U8 then a else a end else return b end\n"
      "      else\n"
      "        b\n"
      "      end\n"
      "    else\n"
      "      b\n"
      "    end", body_error},

    // A `break` value that leaves an iftype follows the same rule.
    {"fun f[A: Any val](c: Bool, a: A, b: A): A =>\n"
      "    while c do iftype A <: Key val then break a else break b end\n"
      "    else b end", body_error},
    {"fun f[A: Any val](c: Bool, a: A, b: A): A =>\n"
      "    if c then\n"
      "      while c do iftype A <: Key val then break a else break b end\n"
      "      else b end\n"
      "    else\n"
      "      b\n"
      "    end", body_error},
    {"fun f[A: Any val](c: Bool, a: A, b: A): A =>\n"
      "    repeat\n"
      "      if c then iftype A <: Key val then break a end end\n"
      "      b\n"
      "    until c end", body_error},
    {"fun f[A: Any val](c: Bool, d: Bool, a: A, b: A): A =>\n"
      "    while c do\n"
      "      iftype A <: Key val then break if d then a else b end end\n"
      "      b\n"
      "    else\n"
      "      b\n"
      "    end", body_error},
    {"fun f[A: Key #read](c: Bool, y: A->Foo ref, p: Foo val): Foo val =>\n"
      "    while c do iftype A <: Key val then break y else break p end\n"
      "    else p end", body_error},

    // The loop is an argument.
    {"fun take[A: Any val](x: A) => None\n"
      "  fun f[A: Any val](c: Bool, a: A, b: A) =>\n"
      "    take[A](while c do\n"
      "      iftype A <: Key val then break a else break b end\n"
      "    else b end)", "argument not assignable to parameter"},

    // The `break` value has its own iftype, which changes no type.
    {"fun f[A: Any val, B: Any val](c: Bool, a: A, b: A): A =>\n"
      "    while c do\n"
      "      iftype A <: Key val then\n"
      "        break iftype B <: U8 then a else b end\n"
      "      end\n"
      "      b\n"
      "    else\n"
      "      b\n"
      "    end", body_error},

    // The `break` value leaves no iftype, but the value of its loop does.
    {"fun f[A: Any val](c: Bool, d: Bool, a: A, b: A): A =>\n"
      "    if c then\n"
      "      iftype A <: Key val then\n"
      "        while d do break a else return b end\n"
      "      else\n"
      "        b\n"
      "      end\n"
      "    else\n"
      "      b\n"
      "    end", body_error},

    // A number literal gets the type that `A` has in the branch.
    {"fun f[A: (U8 | U16)](c: Bool, b: A): A =>\n"
      "    while c do iftype A <: U8 then break 1 else break b end\n"
      "    else b end", body_error},

    // The `break` value leaves two iftypes, and only the outer one changes its
    // type.
    {"fun f[A: Any val, B: Any val](c: Bool, a: A, b: A): A =>\n"
      "    while c do\n"
      "      iftype A <: Key val then\n"
      "        iftype B <: U8 then break a end\n"
      "      end\n"
      "      b\n"
      "    else\n"
      "      b\n"
      "    end", body_error},

    // Not a constructor call, or one that can't be recovered.
    {"fun f[A](c: Bool, r: Foo ref): Foo val =>\n"
      "    if c then iftype A <: U8 then r else Foo end else Foo end",
      body_error},
    {"fun f[A](c: Bool, r: Foo ref): Holder val =>\n"
      "    if c then iftype A <: U8 then Holder(r) else Holder(r) end\n"
      "    else Holder(r) end", body_error},
    {"fun f[A](c: Bool, s: S val): S val =>\n"
      "    if c then iftype A <: U8 then S2 else s end else s end",
      struct_error},

    // For an iso receiver, each branch has to be sendable, or fit a sendable
    // type of the whole argument, without constructor recovery. Foo ref^ does
    // neither.
    {"fun f[A](t: Taker iso, c: Bool, v: Foo val) =>\n"
      "    t.take(if c then iftype A <: U8 then Foo else v end else v end)",
      "receiver type is not a subtype of target type"},

    // In a partial application or an FFI call, constructor calls aren't
    // recovered in an `if`.
    {"fun f[A](c: Bool, s: S val) =>\n"
      "    P~g(if c then iftype A <: U8 then S else s end else s end)",
      struct_error},
    {"fun f[A](c: Bool, s: S val) =>\n"
      "    @ffi(if c then iftype A <: U8 then S else s end else s end)",
      struct_error}
  };

  for(const auto& test : cases)
  {
    SCOPED_TRACE(test.method);
    std::string src =
      "use @ffi[None](s: S val)\n"
      "class Key\n"
      "class Foo\n"
      "  new create() => None\n"
      "class Holder\n"
      "  new create(f: Foo ref) => None\n"
      "class Box[T]\n"
      "  new create() => None\n"
      "struct S\n"
      "  new create() => None\n"
      "struct S2\n"
      "  new create() => None\n"
      "class Taker\n"
      "  fun ref take(f: Foo val) => None\n"
      "primitive P\n"
      "  fun g(s: S val) => None\n"
      "  " + std::string(test.method);

    TEST_ERRORS_1(src.c_str(), test.error);
    TearDown();
    SetUp();
  }
}

TEST_F(RecoverTest, CantAutoRecover_IftypeInOtherControlFlowErrorType)
{
  // The error has the type that the value has outside the iftype that it leaves.
  // Only an error for an iftype around the `if` or the loop shows the type of a
  // branch.
  const char* src1 =
    "class val V\n"
    "  new val create() => None\n"
    "primitive P[A: Any val, B: Any val]\n"
    "  fun f(c: Bool, a: A, b: A): A =>\n"
    "    iftype B <: U8 then\n"
    "      if c then iftype A <: V then a else b end else b end\n"
    "    else\n"
    "      b\n"
    "    end";

  DO(test_expected_error_with_frame(src1, "ir",
    "function body isn't the result type",
    "this branch's value has type V val"));

  TearDown();
  SetUp();

  const char* src2 =
    "class val V\n"
    "  new val create() => None\n"
    "primitive P[A: Any val, B: Any val]\n"
    "  fun f(c: Bool, a: A, b: A): A =>\n"
    "    iftype B <: U8 then\n"
    "      while c do iftype A <: V then break a else break b end else b end\n"
    "    else\n"
    "      b\n"
    "    end";

  DO(test_expected_error_with_frame(src2, "ir",
    "function body isn't the result type",
    "this branch's value has type V val"));
}

// Whether an expression in `ast` has a union with a struct as its type. Skips
// the type of a TK_CASES, which isn't an expression and can keep the union.
static bool has_struct_union(ast_t* ast)
{
  ast_t* type = ast_type(ast);

  if((ast_id(ast) != TK_CASES) && (type != NULL) &&
    (ast_id(type) == TK_UNIONTYPE))
  {
    for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
    {
      if((ast_id(m) == TK_NOMINAL) &&
        (ast_id((ast_t*)ast_data(m)) == TK_STRUCT))
        return true;
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(has_struct_union(child))
      return true;
  }

  return false;
}

TEST_F(RecoverTest, CanAutoRecover_BranchesInInferredArgument)
{
  const char* bodies[] =
  {
    // The type of the parameter names a type parameter that isn't inferred
    // when the argument gets its type.
    "P.take(U8(1), if c then B[U8] else p end)",
    "P.ptr(U8(1), if c then Pointer[U8] else q end)",
    "P.last(if c then B[U8] else p end, U8(1))",
    "P.take(where y = if c then B[U8] else p end, x = U8(1))",
    "P.take(U8(1), match c | true => B[U8] else p end)",
    "P.take(U8(1), try if c then error end; B[U8] else p end)",
    "P.take(U8(1), while c do B[U8] else p end)",
    "P.take(U8(1), while c do break (if d then B[U8] else p end) else p end)",
    "P.take(U8(1), repeat if d then continue end; B[U8] until c else p end)",
    "P.take(U8(1), ifdef debug then B[U8] else p end)",
    "P.take(U8(1), with x = D do if c then B[U8] else p end end)",
    "P.take(U8(1), if c then p elseif d then if c then B[U8] else p end\n"
    "      else p end)",
    "P.take(U8(1), match c | true => if d then B[U8] else p end else p end)",
    "P.>take(U8(1), if c then B[U8] else p end)",
    "P(U8(1)) = if c then B[U8] else p end",

    // The inner `if` that returns has no type.
    "P.take(U8(1), if c then if d then return else return end else\n"
    "      if d then B[U8] else p end end)",
    "P.take(U8(1), (None; if c then B[U8] else p end))",
    "P.take(U8(1), if c then if d then B[U8] else p end else p end)",
    "P.take(U8(1), if c then if d then B[U8] else p end else B[U8] end)",
    "P.take(U8(1), iftype X <: U8 then B[U8] else p end)",
    "P.take(U8(1), if c then iftype X <: U8 then B[U8] else p end else p end)",
    "P.dflt(if c then B[U8] else p end)",

    // A generic constructor, and a call in an argument of an inferred call.
    "G(U8(1), if c then B[U8] else p end)",
    "G.other(if c then B[U8] else p end, U8(1))",
    "P.take(P.take(U8(1), if c then B[U8] else p end), p)",

    // The capability of the parameter depends on the type argument.
    "P.view(v, if c then B[U8] else p end)",

    // The receiver is a union, and the type of the parameter names a type
    // parameter in both members.
    "z.take(U8(1), if c then B[U8] else p end)",

    // Only one member does, so the other one gives a declared type before the
    // inference.
    "u.take(U8(1), if c then B[U8] else p end)",

    // The branches combine without a union.
    "P.boxed(U8(1), if c then recover iso B[U8] end else p end)",

    // Each branch of an iftype that goes directly to the parameter has to fit,
    // not the union of them.
    "P.boxed(U8(1), iftype X <: U8 then B[U8] else p end)",
    "P.boxed(U8(1), iftype X <: U8 then r else p end)",
    "P.boxed(U8(1), (None; iftype X <: U8 then B[U8] else p end))",
    "G.boxed(U8(1), iftype X <: U8 then B[U8] else p end)"
  };

  // The members of the receiver's union take types that don't combine, so no
  // type is valid for the iftype. Its type stays the union of its branches'
  // types.
  const char* keeps_union =
    "w.take(a, iftype X <: U8 then recover B[U8] end else\n"
    "      recover B[X] end end)";

  // A class is an error here, also with written type arguments, because the
  // union is the type of the iftype.
  const char* struct_only =
    "P~take(U8(1), iftype X <: U8 then B[U8] else p end)";

  for(const char* kind : {"class", "struct"})
  {
    std::vector<const char*> all(std::begin(bodies), std::end(bodies));
    all.push_back(keeps_union);

    if(strcmp(kind, "struct") == 0)
      all.push_back(struct_only);

    for(const char* body : all)
    {
      SCOPED_TRACE(std::string(kind) + ": " + body);
      std::string src =
        "class K\n"
        "class D\n"
        "  new create() => None\n"
        "  fun dispose() => None\n" +
        std::string(kind) + " B[T]\n"
        "  new create() => None\n"
        "primitive P\n"
        "  fun take[A](x: A, y: B[A] val): A => x\n"
        "  fun last[A](y: B[A] val, x: A) => None\n"
        "  fun dflt[A = U8](y: B[A] val) => None\n"
        "  fun view[A: K #read](x: A, y: A->B[U8] ref) => None\n"
        "  fun boxed[A](x: A, y: B[A] box) => None\n"
        "  fun ptr[A](x: A, y: Pointer[A] val) => None\n"
        "  fun update[A](x: A, value: B[A] val) => None\n"
        "class G[A]\n"
        "  new create(x: A, y: B[A] val) => None\n"
        "  new other(y: B[A] val, x: A) => None\n"
        "  new boxed(x: A, y: B[A] box) => None\n"
        "primitive M3\n"
        "  fun take[A](x: A, y: B[A] ref) => None\n"
        "primitive M1\n"
        "  fun take[A](x: A, y: B[U8] val) => None\n"
        "primitive M2\n"
        "  fun take[A](x: A, y: B[A] val) => None\n"
        "primitive M4\n"
        "  fun take[A](x: A, y: B[A] val) => None\n"
        "primitive R[X: Any val]\n"
        "  fun f(c: Bool, d: Bool, p: B[U8] val, r: B[U8] ref, v: K val,\n"
        "    q: Pointer[U8] val, a: X, u: (M1 | M2), w: (M2 | M3),\n"
        "    z: (M2 | M4))\n"
        "  =>\n"
        "    " + std::string(body) + "\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    R[U8].f(true, true, B[U8], B[U8], K, Pointer[U8], 1,\n"
        "      M1, M2, M2)\n"
        "    R[U16].f(true, true, B[U8], B[U8], K, Pointer[U8], 1,\n"
        "      M2, M3, M4)";

      TEST_COMPILE_IR(src.c_str());

      EXPECT_EQ((body == keeps_union) && (strcmp(kind, "struct") == 0),
        has_struct_union(program));

      TearDown();
      SetUp();
    }

    // In a constructor, an argument can set a field, so when an argument gets
    // its type matters.
    SCOPED_TRACE(std::string(kind) + " in a constructor");
    std::string src =
      std::string(kind) + " B[T]\n"
      "  new create() => None\n"
      "class C\n"
      "  var _x: U8\n"
      "  new create(c: Bool, p: B[U8] val) =>\n"
      "    this.g(match c | true => _x = 1; U8(1) else _x = 2; U8(2) end,\n"
      "      if c then B[U8] else p end)\n"
      "  fun tag g[A](x: A, y: B[A] val) => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    C(true, B[U8])";

    TEST_COMPILE_IR(src.c_str());
    EXPECT_FALSE(has_struct_union(program));
    TearDown();
    SetUp();
  }
}

TEST_F(RecoverTest, CantAutoRecover_BranchesInInferredArgument)
{
  const char* struct_error = "a struct can't be a member of a union type";
  const char* arg_error = "argument not assignable to parameter";

  struct { const char* body; const char* error; } cases[] =
  {
    // Constructor calls aren't recovered for a `box`, so the union stays.
    {"P.boxed(U8(1), if c then B[U8] else p end)", struct_error},

    // Nothing else gives the type argument, and the union doesn't.
    {"P.only(if c then B[U8] else p end)",
      "could not infer the type arguments of 'only'"},

    // The type of the parameter is the type parameter.
    {"P.top(if c then B[U8] else p end)",
      "a struct cannot be used as a type argument"},
    {"NullablePointer(if c then B[U8] else p end)", struct_error},

    // A branch can't be recovered, or has another type.
    {"P.take(U8(1), if c then r else p end)", struct_error},
    {"P.take(U8(1), if c then B[U8].from(s) else p end)", struct_error},

    // The message has the type after the inner `if` is recovered.
    {"P.take(U8(1), if c then if c then B[U8] else p end else r end)",
      "would have the type (B[U8 val] val | B[U8 val] ref)"},

    // The types of the branches have no common type, or none that fits.
    {"P.take(U16(1), if c then B[U8] else p end)", struct_error},
    {"P.take(U8(1), if c then B[U8] else S end)", struct_error},
    {"P.take(U8(1), if c then B[U8] else None end)", struct_error},

    // Another argument has the error.
    {"P.take(U8(\"\"), if c then B[U8] else p end)", arg_error},
    {"P.take(U8(1), if c then B[U8] else p end, 1)", "too many arguments"},

    // For an element of a tuple or an array, the error comes before the
    // inference.
    {"P.tbox(U8(1), (if c then B[U8] else p end, 1))", struct_error},
    {"P.abox(U8(1), [if c then B[U8] else p end])", struct_error},

    // In a partial application, constructor calls are only recovered in an
    // iftype that is itself the argument.
    {"P~take(U8(1), if c then B[U8] else p end)", struct_error},

    // For an iso receiver, each branch has to be sendable, or fit a sendable
    // type of the whole argument, without constructor recovery. B[U8] ref^ does
    // neither.
    {"t.take(U8(1), if c then B[U8] else p end)",
      "receiver type is not a subtype of target type"}
  };

  for(const auto& test : cases)
  {
    SCOPED_TRACE(test.body);
    std::string src =
      "struct B[T]\n"
      "  new create() => None\n"
      "  new from(s: String ref) => None\n"
      "struct S\n"
      "  new create() => None\n"
      "class Rcv\n"
      "  fun ref take[A](x: A, y: B[A] val) => None\n"
      "primitive P\n"
      "  fun take[A](x: A, y: B[A] val) => None\n"
      "  fun boxed[A](x: A, y: B[A] box) => None\n"
      "  fun tbox[A](x: A, y: (B[A] box, U8)) => None\n"
      "  fun abox[A](x: A, y: Array[B[A] box]) => None\n"
      "  fun only[A](y: B[A] val) => None\n"
      "  fun top[A](x: A) => None\n"
      "primitive R\n"
      "  fun f(c: Bool, p: B[U8] val, r: B[U8] ref, s: String ref,\n"
      "    t: Rcv iso)\n"
      "  =>\n"
      "    " + std::string(test.body);

    TEST_ERRORS_1(src.c_str(), test.error);
    TearDown();
    SetUp();
  }

  // Each branch of the iftype fits the parameter, whose type is a `box` in the
  // then branch. The inner `if` still has a struct union as its type.
  const char* src1 =
    "class K\n"
    "struct B[T]\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun view[A: K #read](x: A, y: A->B[U8] ref) => None\n"
    "primitive R\n"
    "  fun f[X: K #read](c: Bool, p: B[U8] val, v: X, y: X->B[U8] ref) =>\n"
    "    P.view(v,\n"
    "      iftype X <: K box then if c then B[U8] else p end else y end)";

  TEST_ERRORS_1(src1, struct_error);

  TearDown();
  SetUp();

  // The error is reported once, for the inner `if`.
  const char* src2 =
    "struct B[T]\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun boxed[A](x: A, y: B[A] box) => None\n"
    "  fun f(c: Bool, p: B[U8] val) =>\n"
    "    boxed(U8(1), if c then if c then B[U8] else p end else B[U8] end)";

  TEST_ERRORS_1(src2, struct_error);
  check_error_at(0, 6, 28);
}

TEST_F(RecoverTest, CantAutoRecover_ControlFlowInvalidBranches)
{
  const char* src1 =
    "class Foo\n"
    "  new create() => None\n"
    "class Holder\n"
    "  var g: Foo box = Foo\n"
    "primitive P\n"
    "  fun f(h: Holder iso, c: Bool, existing: Foo box) =>\n"
    "    h.g = if c then Foo else existing end";

  TEST_ERRORS_1(src1, "not safe to write right side to left side");

  TearDown();
  SetUp();

  const char* src2 =
    "class Foo\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f(c: Bool, r: Foo ref): Foo val =>\n"
    "    while c do break r else Foo end";

  TEST_ERRORS_1(src2, "function body isn't the result type");

  TearDown();
  SetUp();

  // `break` inside an `iftype` does not carry the `iftype`'s narrowing outside.
  const char* src3 =
    "class Key\n"
    "class Foo\n"
    "  new create() => None\n"
    "class G[A: Key #read]\n"
    "  fun f(c: Bool, y: A->Foo ref): A->Foo ref =>\n"
    "    while c do\n"
    "      iftype A <: Key val then\n"
    "        break Foo\n"
    "      else\n"
    "        break y\n"
    "      end\n"
    "    else\n"
    "      y\n"
    "    end";

  TEST_ERRORS_1(src3, "function body isn't the result type");

  TearDown();
  SetUp();

  // An `iftype` inside an `if` doesn't narrow the declared type.
  const char* src4 =
    "class Key\n"
    "class Foo\n"
    "  new create() => None\n"
    "class G[A: Key #read]\n"
    "  fun f(c: Bool, y: A->Foo ref): A->Foo ref =>\n"
    "    if c then (iftype A <: Key val then Foo else y end) else y end";

  TEST_ERRORS_1(src4, "function body isn't the result type");

  TearDown();
  SetUp();

  // `try Foo.partial_create()? then None end` has an implicit `else None`.
  const char* src5 =
    "class Foo\n"
    "  new partial_create() ? => error\n"
    "primitive P\n"
    "  fun f(): Foo val =>\n"
    "    try Foo.partial_create()? then None end";

  TEST_ERRORS_1(src5, "function body isn't the result type");

  TearDown();
  SetUp();

  const char* src6 =
    "struct S\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f(c: Bool, r: S ref, v: S val): S box =>\n"
    "    if c then r else v end";

  TEST_ERRORS_1(src6, "can't be a member of a union");

  TearDown();
  SetUp();

  // `S box` does not trigger constructor recovery, so `S` and `S val` remain a
  // union.
  const char* src7 =
    "struct S\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f(c: Bool, v: S val): S box =>\n"
    "    if c then S else v end";

  TEST_ERRORS_1(src7, "can't be a member of a union");

  TearDown();
  SetUp();

  // Distinct struct types in a non-iftype `if` cannot pass to bare
  // `Pointer[None]`, whether non-constructors or constructors.
  const char* src8 =
    "primitive P\n"
    "  fun f(b: @{(Pointer[None] val)}, c: Bool,\n"
    "    p1: Pointer[U8] val, p2: Pointer[U16] val)\n"
    "  =>\n"
    "    b(if c then p1 else p2 end)";

  TEST_ERRORS_1(src8, "can't be a member of a union");

  TearDown();
  SetUp();

  const char* src9 =
    "primitive P\n"
    "  fun f(b: @{(Pointer[None] val)}, c: Bool) =>\n"
    "    b(if c then Pointer[U8] else Pointer[U16] end)";

  TEST_ERRORS_1(src9, "can't be a member of a union");

  TearDown();
  SetUp();

  // A `break` inside an `iftype` does not carry that `iftype`'s narrowing to
  // the loop's target.
  const char* src10 =
    "class Key\n"
    "struct S\n"
    "  new create() => None\n"
    "class G[A: Key #read]\n"
    "  fun f(c: Bool, d: Bool, y: A->S ref): A->S ref =>\n"
    "    while c do\n"
    "      iftype A <: Key val then\n"
    "        break (if d then S else y end)\n"
    "      else\n"
    "        break y\n"
    "      end\n"
    "    else\n"
    "      y\n"
    "    end";

  TEST_ERRORS_1(src10, "can't be a member of a union");

  TearDown();
  SetUp();

  const char* src11 =
    "primitive P\n"
    "  fun f(c: Bool, p: Pointer[U16] val): Pointer[U8] val =>\n"
    "    if c then Pointer[U8] else p end";

  TEST_ERRORS_1(src11, "can't be a member of a union");

  TearDown();
  SetUp();

  const char* src12 =
    "struct S\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f(c: Bool): Any val =>\n"
    "    if c then S else None end";

  TEST_ERRORS_1(src12, "can't be a member of a union");

  TearDown();
  SetUp();

  // The declared type is an `S val` only with the narrowing of an `iftype` that
  // is inside an `if`. The other branches jump away, so only the inner `if` can
  // form the union.
  const char* src13 =
    "class Key\n"
    "struct S\n"
    "  new create() => None\n"
    "class G[A: Key #read]\n"
    "  fun f(c: Bool, d: Bool, s: S val, y: A->S ref): A->S ref =>\n"
    "    if c then\n"
    "      iftype A <: Key val then\n"
    "        (if d then S else s end)\n"
    "      else\n"
    "        return y\n"
    "      end\n"
    "    else\n"
    "      return y\n"
    "    end";

  TEST_ERRORS_1(src13, "can't be a member of a union");

  TearDown();
  SetUp();

  // Non-iftype control expression cannot recover member-by-member against an
  // uncollapsed union-receiver intersection parameter (`Foo ref & Foo val`).
  const char* src14 =
    "class Foo\n"
    "  new create() => None\n"
    "class A\n"
    "  fun take(x: Foo val) => None\n"
    "class B\n"
    "  fun take(x: Foo ref) => None\n"
    "primitive P\n"
    "  fun f(u: (A | B), c: Bool, i: Foo iso) =>\n"
    "    u.take(if c then Foo else consume i end)";

  TEST_ERRORS_1(src14, "argument not assignable to parameter");

  TearDown();
  SetUp();

  const char* src15 =
    "struct S\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f(c: Bool, s: S val) =>\n"
    "    let x = if c then S else s end";

  TEST_ERRORS_1(src15, "can't be a member of a union");

  TearDown();
  SetUp();

  const char* src16 =
    "struct S\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f(c: Bool, s: S val) =>\n"
    "    _ = if c then S else s end";

  TEST_ERRORS_1(src16, "can't be a member of a union");

  TearDown();
  SetUp();

  // An `as` branch alongside a constructor branch does not recover to `val`.
  const char* src17 =
    "class Foo\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f(c: Bool, x: Any ref): Foo val ? =>\n"
    "    if c then (x as Foo ref) else Foo end";

  TEST_ERRORS_1(src17, "function body isn't the result type");

  const char* const branch_bodies[] =
  {
    "while c do break (if d then break r else Foo end) else Foo end",
    "while c do (while d do break Foo else break r end); break Foo\n"
    "    else Foo end",
    "while if c then break r else false end do Foo else Foo end",
    "while c do r else Foo end",
    "while c do break Foo else r end",
    "repeat Foo until if c then break r else true end end",
    "repeat if c then break Foo else r end until d end",
    "repeat if c then break r else Foo end until d end",
    "repeat if c then continue else break Foo end until d else r end",
    "ifdef debug then Foo else r end",
    "match c | true => Foo else r end",
  };

  for(const char* body : branch_bodies)
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "class Foo\n"
      "  new create() => None\n"
      "primitive P\n"
      "  fun f(c: Bool, d: Bool, r: Foo ref): Foo val =>\n"
      "    ") + body;
    SCOPED_TRACE(body);
    TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

TEST_F(RecoverTest, CanAutoRecover_ArrayElements)
{
  const char* src =
    "class Foo\n"
    "  new create() => None\n"
    "  new from_u8(x: U8) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = [as Foo val: Foo; Foo.from_u8(1)]\n"
    "    let b: Array[Foo val] = [Foo; Foo.from_u8(2)]\n"
    "    let c: Array[Foo val] val = [Foo; Foo.from_u8(3)]\n"
    "    let d = [as Foo iso: if true then Foo else Foo.from_u8(4) end]\n"
    "    let e: Array[Foo val] = [if true then Foo else Foo.from_u8(5) end]";

  TEST_COMPILE_IR(src);
}

TEST_F(RecoverTest, CantAutoRecover_ArrayElementNonSendable)
{
  const char* src1 =
    "class Foo\n"
    "  new from_ref(a: Array[U8] ref) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r: Array[U8] ref = [1]\n"
    "    let a = [as Foo val: Foo.from_ref(r)]";

  TEST_ERRORS_1(src1, "array element not a subtype of specified array type");

  TearDown();
  SetUp();

  const char* src2 =
    "class Foo\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r: Foo ref = Foo\n"
    "    let a = [as Foo val: if true then Foo else r end]";

  TEST_ERRORS_1(src2, "array element not a subtype of specified array type");

  TearDown();
  SetUp();

  // Multi-candidate array element inference omits automatic constructor
  // recovery per design/language/type-inference.md.
  const char* src3 =
    "class Foo\n"
    "  new create() => None\n"
    "class Bar\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let xs: (Array[Foo val] | Array[Bar val]) = [Foo]";

  TEST_ERRORS_1(src3, "right side must be a subtype of left side");
}

TEST_F(RecoverTest, CanAutoRecover_NonLiftingCtorPreservesType)
{
  // `new iso` must keep `Foo iso^` instead of downgrading to `Foo trn^`,
  // `new trn` lifts to `Foo iso^` or `Foo val` while staying `Foo trn^` for
  // `Foo trn`, and `new box` lifts to `Foo val`.
  const char* src =
    "class Foo\n"
    "  new iso create() => None\n"
    "  new trn make_trn() => None\n"
    "  new box make_box() => None\n"
    "  new val make_val() => None\n"
    "class Holder\n"
    "  var f: Foo trn = Foo\n"
    "  var v: Foo val = Foo\n"
    "primitive P\n"
    "  fun noop() => None\n"
    "  fun trn_to_iso(): Foo iso^ => Foo.make_trn()\n"
    "  fun box_to_val(): Foo val => Foo.make_box()\n"
    "  fun write_iso(h: Holder iso) =>\n"
    "    h.f = Foo\n"
    "    h.f = (noop(); Foo)\n"
    "    h.v = Foo.make_trn()\n"
    "    let x: Foo val = Foo.make_val()\n"
    "    let y: Foo trn = Foo.make_trn()\n"
    "    let i: Foo iso = trn_to_iso()\n"
    "    let bv: Foo val = box_to_val()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.write_iso(Holder)";

  TEST_COMPILE_IR(src);

  TearDown();
  SetUp();

  const char* bad_trn_write =
    "class Foo\n"
    "  new iso create() => None\n"
    "  new trn make_trn() => None\n"
    "class Holder\n"
    "  var f: Foo trn = Foo\n"
    "primitive P\n"
    "  fun f(h: Holder iso) =>\n"
    "    h.f = Foo.make_trn()";

  TEST_ERRORS_1(bad_trn_write, "not safe to write right side to left side");

  TearDown();
  SetUp();

  const char* bad_box_to_iso =
    "class Foo\n"
    "  new box make_box() => None\n"
    "primitive P\n"
    "  fun f(): Foo iso^ => Foo.make_box()";

  TEST_ERRORS_1(bad_box_to_iso, "function body isn't the result type");

  TearDown();
  SetUp();

  const char* bad_box_to_trn =
    "class Foo\n"
    "  new box make_box() => None\n"
    "primitive P\n"
    "  fun f(): Foo trn^ => Foo.make_box()";

  TEST_ERRORS_1(bad_box_to_trn, "function body isn't the result type");
}

TEST_F(RecoverTest, CanAutoRecover_ViewpointTargets)
{
  const char* src =
    "class Key\n"
    "  fun box take(x: this->Foo ref) => None\n"
    "class Other\n"
    "  fun box take(x: this->Foo ref) => None\n"
    "class Foo\n"
    "  new create() => None\n"
    "  new from_u8(x: U8) => None\n"
    "  new from_trn(x: Array[U8] trn) => None\n"
    "type VP[A: Key #read] is A->Foo ref\n"
    "type VP2[B: Other #read] is B->Foo ref\n"
    "type TrnEph is Foo trn^\n"
    "class G[A: Key #read, B: Other #read]\n"
    "  new ref create() => None\n"
    "  fun branch(y: A->Foo ref): A->Foo ref =>\n"
    "    iftype A <: Key val then Foo else y end\n"
    "  fun branch_args(t: Array[U8] trn, y: A->Foo ref): A->Foo ref =>\n"
    "    iftype A <: Key val then\n"
    "      let a: A->Foo ref = Foo.from_u8(1)\n"
    "      Foo.from_trn(consume t)\n"
    "    else\n"
    "      y\n"
    "    end\n"
    "  fun if_in_iftype(c: Bool, y: A->Foo ref): A->Foo ref =>\n"
    "    iftype A <: Key val then\n"
    "      if c then Foo else Foo end\n"
    "    else\n"
    "      y\n"
    "    end\n"
    "  fun early_return(y: A->Foo ref): A->Foo ref =>\n"
    "    iftype A <: Key val then return Foo end\n"
    "    y\n"
    "  fun nested_arrow(y: A->B->Foo ref): A->B->Foo ref =>\n"
    "    iftype A <: Key val then\n"
    "      iftype B <: Other val then Foo else y end\n"
    "    else\n"
    "      y\n"
    "    end\n"
    "  fun outer_val_arrow(): val->(B->Foo ref) =>\n"
    "    Foo\n"
    "  fun union_receiver_arrow(u: (Key val | Other val)) =>\n"
    "    u.take(Foo)\n"
    "  fun generic_union_receiver_arrow(u: (A | B)) =>\n"
    "    iftype A <: Key val then\n"
    "      iftype B <: Other val then u.take(Foo) end\n"
    "    end\n"
    "  fun alias_target(y: VP[A]): VP[A] =>\n"
    "    iftype A <: Key val then Foo else y end\n"
    "  fun nested_alias_arrow(y: A->VP2[B]): A->VP2[B] =>\n"
    "    iftype A <: Key val then\n"
    "      iftype B <: Other val then Foo else y end\n"
    "    else\n"
    "      y\n"
    "    end\n"
    "  fun assign_default_array(x: val->Foo ref = Foo)\n"
    "    : Array[val->Foo ref]\n"
    "  =>\n"
    "    let v: val->Foo ref = Foo\n"
    "    [as val->Foo ref: Foo; v; x]\n"
    "  fun to_iso(y: A->Foo iso): A->Foo iso =>\n"
    "    iftype A <: Key ref then Foo else consume y end\n"
    "  fun to_trn(y: A->Foo trn): A->Foo trn =>\n"
    "    iftype A <: Key ref then Foo else consume y end\n"
    "  fun alias_trn_eph(): TrnEph! => Foo\n"
    "class GIso[A: Key iso]\n"
    "  new ref create() => None\n"
    "  fun to_iso(): A->Foo ref => Foo\n"
    "  fun to_iso_arg(): A->Foo ref => Foo.from_u8(1)\n"
    "  fun aliased_trn_eph(): A->TrnEph! => Foo\n"
    "class GTrn[A: Key trn]\n"
    "  new ref create() => None\n"
    "  fun to_trn(): A->Foo ref => Foo\n"
    "  fun to_trn_arg(t: Array[U8] trn): A->Foo ref =>\n"
    "    let a: A->Foo ref = Foo.from_u8(1)\n"
    "    Foo.from_trn(consume t)\n"
    "class InvariantThis\n"
    "  new ref create() => None\n"
    "  fun box make_val(): this->Foo val => Foo\n"
    "class GValLeaf[A: Key #read]\n"
    "  new ref create() => None\n"
    "  fun make_val(): A->Foo val => Foo\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let g = G[Key val, Other val]\n"
    "    let f: Foo val = Foo\n"
    "    g.branch(f)\n"
    "    g.branch_args(recover Array[U8] end, f)\n"
    "    g.if_in_iftype(true, f)\n"
    "    g.early_return(f)\n"
    "    g.nested_arrow(f)\n"
    "    g.outer_val_arrow()\n"
    "    g.union_receiver_arrow(Key)\n"
    "    g.generic_union_receiver_arrow(Key)\n"
    "    g.alias_target(f)\n"
    "    g.nested_alias_arrow(f)\n"
    "    g.assign_default_array()\n"
    "    let t0: Foo box = g.alias_trn_eph()\n"
    "    let gr = G[Key ref, Other val]\n"
    "    let i: Foo tag = gr.to_iso(Foo)\n"
    "    let t: Foo box = gr.to_trn(Foo)\n"
    "    let gi = GIso[Key iso]\n"
    "    let i2: Foo tag = gi.to_iso()\n"
    "    let i3: Foo tag = gi.to_iso_arg()\n"
    "    let v: Foo tag = gi.aliased_trn_eph()\n"
    "    let gt = GTrn[Key trn]\n"
    "    let t2: Foo box = gt.to_trn()\n"
    "    let t3: Foo box = gt.to_trn_arg(recover Array[U8] end)\n"
    "    let it = InvariantThis\n"
    "    let v2: Foo val = it.make_val()\n"
    "    let gv = GValLeaf[Key ref]\n"
    "    let v4: Foo val = gv.make_val()";

  TEST_COMPILE_IR(src);
}

TEST_F(RecoverTest, CantAutoRecover_VaryingOrNonQualifyingTarget)
{
  const char* src1 =
    "class Foo\n"
    "  new create() => None\n"
    "class Boxed\n"
    "  fun box make(): this->Foo ref => Foo";

  TEST_ERRORS_1(src1, "function body isn't the result type");

  TearDown();
  SetUp();

  const char* src2 =
    "class Key\n"
    "class Foo\n"
    "  new create() => None\n"
    "class G[A: Key #read]\n"
    "  fun make(): A->Foo ref => Foo";

  TEST_ERRORS_1(src2, "function body isn't the result type");

  TearDown();
  SetUp();

  const char* src3 =
    "class Foo\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun make(): (Foo val | None) => Foo";

  TEST_ERRORS_1(src3, "function body isn't the result type");

  TearDown();
  SetUp();

  const char* src4 =
    "class Foo\n"
    "  new create() => None\n"
    "class G[T: Any #read]\n"
    "  fun make(y: T): T =>\n"
    "    iftype T <: Foo #read then Foo else y end";

  TEST_ERRORS_1(src4, "function body isn't the result type");

  TearDown();
  SetUp();

  const char* src5 =
    "trait T1\n"
    "trait T2\n"
    "class Foo is (T1 & T2)\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun make(): (T1 val & T2 val) => Foo";

  TEST_ERRORS_1(src5, "function body isn't the result type");

  TearDown();
  SetUp();

  const char* src6 =
    "class Foo\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun make(): (Foo val, Foo val) => (Foo, Foo)";

  TEST_ERRORS_1(src6, "function body isn't the result type");

  TearDown();
  SetUp();

  // Dependent narrowing with an empty narrowed capability set reaches
  // PASS_EXPR. There is no value there, so there is nothing to recover.
  const char* src7 =
    "class Key\n"
    "class Foo\n"
    "  new create() => None\n"
    "class G[A: Key #any, B: (A & Key #read)]\n"
    "  fun make(y: B->Foo ref): B->Foo ref =>\n"
    "    iftype A <: Key iso then Foo else y end";

  TEST_COMPILE(src7);

  TearDown();
  SetUp();

  const char* src8 =
    "class Key\n"
    "class Foo\n"
    "  new from_trn(x: Array[U8] trn) => None\n"
    "class GIso[A: Key iso]\n"
    "  fun make(t: Array[U8] trn): A->Foo ref =>\n"
    "    Foo.from_trn(consume t)";

  TEST_ERRORS_1(src8, "function body isn't the result type");

  TearDown();
  SetUp();

  const char* src9 =
    "class Key\n"
    "class Foo\n"
    "  new from_ref(x: Array[U8] ref) => None\n"
    "class G[A: Key #read]\n"
    "  fun make(r: Array[U8] ref, y: A->Foo ref): A->Foo ref =>\n"
    "    iftype A <: Key val then Foo.from_ref(r) else y end";

  TEST_ERRORS_1(src9, "function body isn't the result type");

  TearDown();
  SetUp();

  const char* src10 =
    "class Key\n"
    "class Foo\n"
    "  new from_ref(x: Array[U8] ref) => None\n"
    "class GTrn[A: Key trn]\n"
    "  fun make(r: Array[U8] ref): A->Foo ref =>\n"
    "    Foo.from_ref(r)";

  TEST_ERRORS_1(src10, "function body isn't the result type");

  TearDown();
  SetUp();

  const char* src11 =
    "class Key\n"
    "class Foo\n"
    "  new from_ref(x: Array[U8] ref) => None\n"
    "class GIso[A: Key iso]\n"
    "  fun make(r: Array[U8] ref): A->Foo ref =>\n"
    "    Foo.from_ref(r)";

  TEST_ERRORS_1(src11, "function body isn't the result type");

  TearDown();
  SetUp();

  // Non-uniform viewpoint whose leaf is a type parameter.
  const char* src12 =
    "class Key\n"
    "class Foo\n"
    "  new create() => None\n"
    "class GArrowLeaf[A: Key #read, T: Foo ref]\n"
    "  fun make(): A->T => Foo";

  TEST_ERRORS_1(src12, "function body isn't the result type");
}

TEST_F(RecoverTest, IsoReceiverCallChecksEachBranchOfAnIftype)
{
  // The branches of the iftype can't combine if B is a struct. Each one still
  // has to be safe to write into the receiver, the same as for a class.
  static const struct { const char* call; bool safe; } cases[] =
  {
    {"h.one(iftype X <: U8 then g else p end)", true},
    {"h.one(iftype X <: U8 then recover B[U8] end else p end)", true},
    {"h.one(iftype X <: U8 then p else return end)", true},
    {"h.take[U8](1, iftype X <: U8 then g else p end)", true},
    {"h.of[X](iftype X <: U8 then p else px end)", true},
    {"h.one(iftype X <: U8 then r else p end)", false},
    {"h.one(iftype X <: U8 then p else r end)", false},
    {"h.one(iftype X <: U8 then B[U8] else p end)", false},
    {"h.one(where y = iftype X <: U8 then r else p end)", false},
    {"h.one(iftype X <: U8 then\n"
      "      iftype X <: U16 then r else p end else p end)", false},
    {"h.one(iftype X <: U8 then (if c then r else r end) else p end)", false},
    {"h.take[U8](1, iftype X <: U8 then r else p end)", false},
    {"t.one(iftype X <: U8 then g else p end)", true},
    {"t.one(iftype X <: U8 then r else p end)", false},

    // Outside of the iftype, only the else branch fits the parameter, so the
    // iftype gets the type of the parameter for a class too.
    {"h.of[X](iftype X <: U8 then p else gx end)", true},
    {"h.of[X](iftype X <: U8 then p else recover B[X] end end)", true},
    {"h.of[X](iftype X <: U8 then p else rx end)", false},
    {"h.of[X](iftype X <: U8 then r else px end)", false},
    {"h.of[X](iftype X <: U8 then p else B[X] end)", false},
    {"h.of[X](iftype X <: U8 then p elseif X <: U16 then px else rx end)",
      false},
    {"h.of[X](iftype X <: U8 then p else (if c then rx else rx end) end)",
      false},
    {"h.pair[X](iftype X <: U8 then (p, 1) else (px, 1) end)", true},
    {"h.pair[X](iftype X <: U8 then (p, 1) else (rx, 1) end)", false},
    {"t.of[X](iftype X <: U8 then p else rx end)", false},

    // Without the parameter, the type of the iftype is a B[X] tag. That isn't
    // enough.
    {"h.of[X](iftype X <: U8 then gx else rx end)", false}
  };

  for(const char* kind : {"class", "struct"})
  {
    for(const auto& c : cases)
    {
      std::string src = std::string(kind) + " B[T]\n"
        "  new create() => None\n"
        "class H\n"
        "  fun ref one(y: B[U8] tag) => None\n"
        "  fun ref of[A](y: B[A] tag) => None\n"
        "  fun ref take[A](x: A, y: B[A] tag) => None\n"
        "  fun ref pair[A](y: (B[A] tag, U8)) => None\n"
        "primitive P[X]\n"
        "  fun f(h: H iso, t: H trn, r: B[U8] ref, p: B[U8] val, g: B[U8] tag,\n"
        "    px: B[X] val, rx: B[X] ref, gx: B[X] tag, c: Bool)\n"
        "  =>\n"
        "    " + c.call + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.safe)
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        TEST_ERRORS_1(src.c_str(),
          "receiver type is not a subtype of target type");
      }
    }
  }
}

TEST_F(RecoverTest, IsoReceiverCallChecksBranchesThatCantCombine)
{
  // A B[X] ref and a B[X] tag combine into a B[X] tag, and a struct can't be in
  // a union with a B[U8]. For both, each branch has to be safe by itself.
#define CALL(kind) \
    kind " B[T]\n" \
    "  new create() => None\n" \
    "class H[X]\n" \
    "  fun ref one(y: B[X] tag) => None\n" \
    "primitive P[X]\n" \
    "  fun f(h: H[X] iso, p: B[U8] val, g: B[X] tag, r: B[X] ref) =>\n" \
    "    h.one(iftype X <: U8 then p elseif X <: U16 then g else r end)\n"

  TEST_ERRORS_1(CALL("class"),
    "receiver type is not a subtype of target type");
  TearDown();
  SetUp();
  TEST_ERRORS_1(CALL("struct"),
    "receiver type is not a subtype of target type");
#undef CALL
}

TEST_F(RecoverTest, AutoRecoverConstructorChecksEachBranchOfAnIftype)
{
#define CALL(arg) \
    "class B[T]\n" \
    "  new create() => None\n" \
    "class K[X]\n" \
    "  new create(y: B[X] tag) => None\n" \
    "primitive P[X]\n" \
    "  fun f(r: B[U8] ref, p: B[U8] val, q: B[X] val) =>\n" \
    "    let k: K[X] iso = K[X](iftype X <: U8 then " arg " else q end)\n"

  TEST_COMPILE(CALL("p"));
  TEST_ERRORS_1(CALL("r"), "right side must be a subtype of left side");
#undef CALL
}

TEST_F(RecoverTest, CantAutoRecover_IsoReceiverCallWithRecoveredBranch)
{
  // Narrowed arrow target (`A->Foo iso` with `A: Key #read`) on an iso
  // receiver: receiver recovery runs before constructor recovery, so `Foo` is
  // still `Foo ref` in the then branch and receiver recovery fails.
  const char* src1 =
    "class Key\n"
    "class Foo\n"
    "  new create() => None\n"
    "class H[A: Key #read]\n"
    "  fun ref take(x: A->Foo iso) => None\n"
    "class G[A: Key #read]\n"
    "  fun f(h: H[A] iso, y: Foo iso) =>\n"
    "    h.take(iftype A <: Key val then Foo else consume y end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[Key val]";

  TEST_ERRORS_1(src1, "receiver type is not a subtype of target type");

  TearDown();
  SetUp();

  const char* src2 =
    "class Key\n"
    "class Foo\n"
    "  new create() => None\n"
    "  new trn make_trn() => None\n"
    "class H[A: Key #read]\n"
    "  fun ref take(x: A->Foo iso) => None\n"
    "class G[A: Key #read]\n"
    "  fun f(h: H[A] iso, y: Foo iso) =>\n"
    "    h.take(iftype A <: Key ref then Foo.make_trn() else consume y end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[Key ref]";

  TEST_ERRORS_1(src2, "receiver type is not a subtype of target type");

  TearDown();
  SetUp();

  const char* src3 =
    "class Foo\n"
    "  new create() => None\n"
    "class H\n"
    "  fun ref take(x: Foo val) => None\n"
    "primitive P\n"
    "  fun f(h: H iso, c: Bool, v: Foo val) =>\n"
    "    h.take(if c then Foo else v end)";

  TEST_ERRORS_1(src3, "receiver type is not a subtype of target type");

  TearDown();
  SetUp();

  const char* src4 =
    "class H\n"
    "  fun ref take(x: Pointer[U8] val) => None\n"
    "primitive P\n"
    "  fun f(h: H iso, c: Bool, p: Pointer[U8] val) =>\n"
    "    h.take(if c then Pointer[U8] else p end)";

  TEST_ERRORS_1(src4, "receiver type is not a subtype of target type");

  TearDown();
  SetUp();

  const char* src5 =
    "class H\n"
    "  fun ref take(x: Pointer[U8] val) => None\n"
    "primitive P\n"
    "  fun f(h: H iso, c: Bool, d: Bool, p: Pointer[U8] val) =>\n"
    "    h.take(\n"
    "      while c do break (if d then Pointer[U8] else p end) else p end)";

  TEST_ERRORS_1(src5, "receiver type is not a subtype of target type");

  TearDown();
  SetUp();

  const char* src6 =
    "class Key\n"
    "class Foo\n"
    "  new create() => None\n"
    "class H[A: Key #read]\n"
    "  fun ref take(x: A->Foo iso) => None\n"
    "class G[A: Key #read]\n"
    "  fun f(h: H[A] iso, c: Bool, y: Foo iso) =>\n"
    "    iftype A <: Key val then\n"
    "      h.take(if c then Foo else consume y end)\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[Key val]";

  TEST_ERRORS_1(src6, "receiver type is not a subtype of target type");

  TearDown();
  SetUp();

  const char* src7 =
    "class Foo\n"
    "  new create() => None\n"
    "class H\n"
    "  fun ref take(x: Foo val) => None\n"
    "primitive P\n"
    "  fun f(h: H trn, c: Bool, v: Foo val) =>\n"
    "    h.take(if c then Foo else v end)";

  TEST_ERRORS_1(src7, "receiver type is not a subtype of target type");

  TearDown();
  SetUp();

  const char* src8 =
    "class Foo\n"
    "  new create() => None\n"
    "class Outer\n"
    "  new create(x: Foo val) => None\n"
    "primitive P\n"
    "  fun f(c: Bool, v: Foo val): Outer iso^ =>\n"
    "    Outer(if c then Foo else v end)";

  TEST_ERRORS_1(src8, "function body isn't the result type");

  TearDown();
  SetUp();

  // Positive control: all branches already val without constructor recovery.
  const char* src9 =
    "class Foo\n"
    "  new create() => None\n"
    "class H\n"
    "  fun ref take(x: Foo val) => None\n"
    "primitive P\n"
    "  fun f(h: H iso, c: Bool, v: Foo val) =>\n"
    "    h.take(if c then v else v end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(H, true, Foo)";

  TEST_COMPILE_IR(src9);

  TearDown();
  SetUp();

  const char* src10 =
    "struct S\n"
    "  new create() => None\n"
    "class H1\n"
    "  fun ref take(x: S val) => None\n"
    "class H2\n"
    "  fun ref take(x: S val) => None\n"
    "primitive P\n"
    "  fun f(h: (H1 iso | H2 iso), c: Bool, s: S val) =>\n"
    "    h.take(if c then S else s end)";

  TEST_ERRORS_1(src10, "receiver type is not a subtype of target type");

  TearDown();
  SetUp();

  // A `.>` chain on a temporary `H iso^` weakens when an `if` argument relies
  // on constructor recovery.
  const char* src11 =
    "class Foo\n"
    "  new create() => None\n"
    "class H\n"
    "  fun ref take(x: Foo val) => None\n"
    "primitive P\n"
    "  fun make_h(): H iso^ => H\n"
    "  fun f(c: Bool, v: Foo val): H iso^ =>\n"
    "    make_h().>take(if c then Foo else v end)";

  TEST_ERRORS_1(src11, "function body isn't the result type");

  TearDown();
  SetUp();

  const char* src12 =
    "class Foo\n"
    "  new create() => None\n"
    "class H\n"
    "  fun ref take(x: Foo val) => None\n"
    "primitive P\n"
    "  fun f(h: H ref, c: Bool, v: Foo val) =>\n"
    "    recover val h.take(if c then Foo else v end); None end";

  TEST_ERRORS_1(src12,
    "can't call method on non-sendable object inside of a recover expression");

  TearDown();
  SetUp();

  // Positive controls for `.>` chaining and outer receiver inside `recover`
  // when all branches are already `Foo val`.
  const char* src13 =
    "class Foo\n"
    "  new create() => None\n"
    "class H\n"
    "  fun ref take(x: Foo val) => None\n"
    "primitive P\n"
    "  fun make_h(): H iso^ => H\n"
    "  fun chain_ok(c: Bool, v: Foo val): H iso^ =>\n"
    "    make_h().>take(if c then v else v end)\n"
    "  fun recover_ok(h: H ref, c: Bool, v: Foo val): None =>\n"
    "    recover val h.take(if c then v else v end); None end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: H iso = P.chain_ok(true, Foo)\n"
    "    let hr: H ref = H\n"
    "    P.recover_ok(hr, true, Foo)";

  TEST_COMPILE_IR(src13);

  TearDown();
  SetUp();

  // The branches can't form a type, because S is a struct. But each of them is
  // safe for a trn receiver.
  const char* src14 =
    "struct S\n"
    "  new trn make_trn() => None\n"
    "  new iso make_iso() => None\n"
    "class H\n"
    "  fun ref take(x: S iso) => None\n"
    "primitive P\n"
    "  fun f(h: H trn, c: Bool, i: S iso) =>\n"
    "    h.take(if c then S.make_trn() else consume i end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: H trn = H\n"
    "    P.f(consume h, true, S.make_iso())";

  TEST_COMPILE_IR(src14);
}

// The type that counts is the one that the branches form, not the parameter's,
// even if only the separate branches fit the parameter.
TEST_F(RecoverTest, AutoRecover_ArgumentThatFitsByItsBranches)
{
  const char* split = "iftype A <: Foo ref then r elseif A <: Foo tag then t "
    "else error end";

  const struct { const char* call; std::string arg; bool ok; } cases[] =
  {
    {"h.take[A]", "iftype A <: Foo tag then t else error end", true},
    {"h.take[A]", "iftype A <: Foo tag then (if c then t else t end) "
      "else error end", true},

    // This is a Foo tag, because a Foo ref is one.
    {"h.take[A]", "iftype A <: Foo tag then (if c then r else t end) "
      "else error end", true},
    {"h.take[A]", "iftype A <: Foo tag then match c | true => r else t end "
      "else error end", true},
    // Each branch of an iftype has to be safe on its own.
    {"h.take[A]", "iftype A <: Foo tag then (iftype B <: U8 then r else t end) "
      "else error end", false},
    {"h.take[A]", "iftype A <: Foo tag then (iftype B <: U8 then t else t end) "
      "else error end", true},
    {"h.take_tag", "iftype A <: Foo ref then r else t end", false},

    {"h.take[A]", "iftype A <: Foo ref then r else error end", false},
    {"h.take[A]", "iftype A <: Foo ref then Foo else error end", false},
    {"h.take[A]", "iftype A <: Foo ref then (if c then Foo else r end) "
      "else error end", false},

    // Each branch fits another type. If A is Foo ref, take gets a Foo ref.
    {"h.take[A]", split, false},
    {"h.take[A]", std::string("(None; ") + split + ")", false},
    {"h.take[A]", std::string("iftype B <: U8 then (") + split + ") "
      "else error end", false},
    {"h.take[A]", "iftype A <: Foo ref then Foo elseif A <: Foo tag then t "
      "else error end", false},
    {"h.take[A]", "iftype A <: Foo ref then (if c then r else r end) "
      "elseif A <: Foo tag then t else error end", false},
    {"h.take[A]", "iftype A <: Foo tag then t elseif A <: Foo ref then r "
      "else error end", false},
    {"h.take_pair[A]", "iftype A <: Foo ref then (r, consume i) "
      "elseif A <: Foo tag then (t, i) else error end", false},
    {"h.take_pair[A]", "iftype A <: Foo tag then (t, i) else error end", true},
    {"w.take[A]", split, false},
    {"u.take[A]", split, false},
    {"h.>take[A]", split, false},

    // The parameters of H and J don't combine into one type.
    {"q.take[A]", "iftype A <: Foo tag then (if c then r else t end) "
      "else error end", true},
    {"q.take[A]", split, false},
    {"q.>take[A]", split, false},
    {"q.take[A]", std::string("iftype B <: U8 then (") + split + ") "
      "else error end", false}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "class Foo\n"
      "  new ref create() => None\n"
      "class Bar\n"
      "class H\n"
      "  fun ref take[A: Any #any](x: (A | Bar ref)) => None\n"
      "  fun ref take_tag(x: Foo tag) => None\n"
      "  fun ref take_pair[A: Any #any](\n"
      "    x: ((Foo tag, Foo iso) | (A, Foo tag))) => None\n"
      "class I\n"
      "  fun ref take[A: Any #any](x: (A | Bar ref)) => None\n"
      "class J\n"
      "  fun ref take[A: Any #any](x: Foo tag) => None\n"
      "primitive P\n"
      "  fun f[A: Any #any, B: Any #any](h: H iso, w: H trn,\n"
      "    u: (H iso | I iso), q: (H iso | J iso), c: Bool, r: Foo ref,\n"
      "    t: Foo tag, i: Foo iso) ?\n"
      "  =>\n"
      "    " + std::string(c.call) + "(" + c.arg + ")\n"
      "    error\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(),
        "receiver type is not a subtype of target type");
    }
  }

  // The same for a constructor whose result has to recover.
  TearDown();
  SetUp();
  std::string src =
    "class Foo\n"
    "class Holder[A: Any #any]\n"
    "  new ref create(x: A) => None\n"
    "primitive P\n"
    "  fun f[A: Any #any](r: Foo ref, t: Foo tag) ? =>\n"
    "    let h: Holder[A] iso = Holder[A](" + std::string(split) + ")\n"
    "    error\n";
  TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");

  // The same for a receiver from outside a recover expression. The object that
  // the recover returns can't get into it.
  TearDown();
  SetUp();
  src =
    "class Foo\n"
    "class Bar\n"
    "class H\n"
    "  fun ref take[A: Any #any](x: (A | Bar ref)) => None\n"
    "class J\n"
    "  fun ref take[A: Any #any](x: Foo tag) => None\n"
    "primitive P\n"
    "  fun f[A: Any #any](q: (H ref | J ref), t: Foo tag): Foo iso^ ? =>\n"
    "    recover\n"
    "      let r: Foo ref = Foo\n"
    "      q.take[A](" + std::string(split) + ")\n"
    "      r\n"
    "    end\n";
  TEST_ERRORS_1(src.c_str(), "can't call method on non-sendable object inside "
    "of a recover expression");
}

TEST_F(RecoverTest, CantAutoRecover_TryThenAliasesControlFlowBranches)
{
  // `try ... then side() end` and `with` must alias branches inside `if` and
  // `while` so a non-ephemeral iso from a branch cannot survive past cleanup.
  const char* src1 =
    "class Foo\n"
    "  new create() => None\n"
    "class Box\n"
    "  var _f: Foo iso = Foo\n"
    "  fun ref get_iso(): Foo iso => _f = Foo\n"
    "  fun ref side() => None\n"
    "  fun ref f(c: Bool): Foo iso =>\n"
    "    try (if c then get_iso() else Foo end) then side() end";

  TEST_ERRORS_1(src1, "function body isn't the result type");

  TearDown();
  SetUp();

  const char* src2 =
    "class Foo\n"
    "  new create() => None\n"
    "class Box\n"
    "  var _f: Foo iso = Foo\n"
    "  fun ref get_iso(): Foo iso => _f = Foo\n"
    "  fun ref side() => None\n"
    "  fun ref f(c: Bool): Foo iso =>\n"
    "    try (while c do break get_iso() else Foo end) then side() end";

  TEST_ERRORS_1(src2, "function body isn't the result type");

  TearDown();
  SetUp();

  const char* src3 =
    "class Foo\n"
    "  new create() => None\n"
    "class Disposable\n"
    "  new ref create() => None\n"
    "  fun dispose() => None\n"
    "class Box\n"
    "  var _f: Foo iso = Foo\n"
    "  fun ref get_iso(): Foo iso => _f = Foo\n"
    "  fun ref f(c: Bool): Foo iso =>\n"
    "    with d = Disposable do if c then get_iso() else Foo end end";

  TEST_ERRORS_1(src3, "function body isn't the result type");

  TearDown();
  SetUp();

  // Positive control: ephemeral constructor calls survive `try ... then`.
  const char* src4 =
    "class Foo\n"
    "  new create() => None\n"
    "class Box\n"
    "  fun ref side() => None\n"
    "  fun ref f(c: Bool): Foo iso^ =>\n"
    "    try (if c then Foo else Foo end) then side() end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Foo iso = Box.f(true)";

  TEST_COMPILE_IR(src4);
}

TEST_F(RecoverTest, CanRecover_StructBranches)
{
  const char* src =
    "struct S\n"
    "  new create() => None\n"
    "struct Holder\n"
    "  let s: S\n"
    "  new create(s': S) => s = s'\n"
    "type SVal is S val\n"
    "class Disposable\n"
    "  new ref create() => None\n"
    "  fun dispose() => None\n"
    "class Taker\n"
    "  new iso create() => None\n"
    "  fun ref take_val(s: S val) => None\n"
    "  fun ref take_box(s: S box) => None\n"
    "class Init\n"
    "  let _s: S val\n"
    "  let _n: U8\n"
    "  new create(c: Bool, p: S val) =>\n"
    "    _s = Caps.id(recover if c then S else p end end)\n"
    "    _n = 1\n"
    "primitive Caps\n"
    "  fun id(s: S val): S val => s\n"
    "  fun to_val(c: Bool, p: S val): S val =>\n"
    "    recover val if c then S else p end end\n"
    "  fun to_val_wider(c: Bool, p: S val): S box =>\n"
    "    recover val if c then S else p end end\n"
    "  fun to_box(c: Bool, p: S val): S box =>\n"
    "    recover box if c then S else p end end\n"
    "  fun to_tag(c: Bool, p: S val): S tag =>\n"
    "    recover tag if c then S else p end end\n"
    "  fun trn_s(): S trn => recover S end\n"
    "  fun to_iso(c: Bool): S iso^ =>\n"
    "    recover iso\n"
    "      let s: S ref = S\n"
    "      if c then s else trn_s() end\n"
    "    end\n"
    "  fun to_trn(c: Bool): S trn^ =>\n"
    "    recover trn if c then S else trn_s() end end\n"
    "  fun iso_from_while(c: Bool, d: Bool): S iso^ =>\n"
    "    recover iso\n"
    "      let s: S ref = S\n"
    "      while d do S else if c then s else trn_s() end end\n"
    "    end\n"
    "  fun iso_from_try(c: Bool, d: Bool): S iso^ =>\n"
    "    recover iso\n"
    "      let s: S ref = S\n"
    "      try\n"
    "        if d then error end\n"
    "        if c then s else trn_s() end\n"
    "      else\n"
    "        s\n"
    "      end\n"
    "    end\n"
    "  fun iso_from_break(c: Bool): S iso^ =>\n"
    "    recover iso\n"
    "      let s: S ref = S\n"
    "      while true do break if c then s else trn_s() end else s end\n"
    "    end\n"
    "  fun three_members(c: Bool, d: Bool, p: S val): S val =>\n"
    "    recover val match c | true => S | d => trn_s() else p end end\n"
    "  fun tuple_outside(c: Bool, p: S val): (S val, U8) =>\n"
    "    (recover if c then S else p end end, U8(1))\n"
    "  fun by_default(c: Bool, p: S val): S val =>\n"
    "    recover if c then S else p end end\n"
    "  fun no_declared_type(c: Bool, p: S val): S val =>\n"
    "    let x = recover val if c then S else p end end\n"
    "    let y = recover if c then S else p end end\n"
    "    if c then x else y end\n"
    "  fun discarded(c: Bool, p: S val) =>\n"
    "    recover val if c then S else p end end\n"
    "    None\n"
    "  fun local(c: Bool, p: S val): S val =>\n"
    "    recover val\n"
    "      let s: S ref = S\n"
    "      if c then s else p end\n"
    "    end\n"
    "  fun non_sendable_arg(c: Bool, p: Holder val): Holder val =>\n"
    "    recover val\n"
    "      let s: S ref = S\n"
    "      if c then Holder(s) else p end\n"
    "    end\n"
    "  fun pointer(c: Bool, p: Pointer[U8] val): Pointer[U8] val =>\n"
    "    recover val if c then Pointer[U8] else p end end\n"
    "  fun alias_member(c: Bool, p: SVal): SVal =>\n"
    "    recover val if c then S else p end end\n"
    "  fun iso_receiver(t: Taker iso, c: Bool, p: S val) =>\n"
    "    t.take_val(recover val if c then S else p end end)\n"
    "    t.take_box(recover val if c then S else p end end)\n"
    "  fun nested_recover(c: Bool, p: S val): S val =>\n"
    "    recover val recover if c then S else p end end end\n"
    "  fun tuple(c: Bool, p: S val): (S val, U8, S val) =>\n"
    "    recover val\n"
    "      let s: S ref = S\n"
    "      (if c then s else p end, U8(1), s)\n"
    "    end\n"
    "  fun tuple_box(c: Bool, p: S val): (S box, U8 box) =>\n"
    "    recover box (if c then S else p end, U8(1)) end\n"
    "  fun tuple_tag(c: Bool, p: S val): (S tag, U8 tag) =>\n"
    "    recover tag (if c then S else p end, U8(1)) end\n"
    "primitive Control[A]\n"
    "  fun nested(c: Bool, d: Bool, p: S val): S val =>\n"
    "    recover if c then if d then S else p end else p end end\n"
    "  fun nested_no_inner_union(c: Bool, d: Bool, p: S val): S val =>\n"
    "    recover if c then if d then S else S end else p end end\n"
    "  fun from_match(c: Bool, p: S val): S val =>\n"
    "    recover match c | true => S else p end end\n"
    "  fun in_match(c: Bool, d: Bool, p: S val): S val =>\n"
    "    recover\n"
    "      match c | true => if d then S else p end else p end\n"
    "    end\n"
    "  fun from_try(c: Bool, p: S val): S val =>\n"
    "    recover try if c then error end; S else p end end\n"
    "  fun from_try_then(c: Bool, p: S val): S val =>\n"
    "    recover try if c then error end; S else p then None end end\n"
    "  fun before_then(c: Bool, p: S val): S val =>\n"
    "    recover\n"
    "      let s: S ref = S\n"
    "      try if c then s else p end then None end\n"
    "    end\n"
    "  fun from_while(c: Bool, p: S val): S val =>\n"
    "    recover while c do S else p end end\n"
    "  fun in_while(c: Bool, p: S val): S val =>\n"
    "    recover while c do if c then S else p end else p end end\n"
    "  fun from_break(c: Bool, p: S val): S val =>\n"
    "    recover while true do break if c then S else p end else p end end\n"
    "  fun from_repeat(c: Bool, p: S val): S val =>\n"
    "    recover repeat if c then break p end; S until true end end\n"
    "  fun from_with(c: Bool, p: S val): S val =>\n"
    "    recover with d = Disposable do if c then S else p end end end\n"
    "  fun from_ifdef(p: S val): S val =>\n"
    "    recover ifdef debug then S else p end end\n"
    "  fun from_iftype(p: S val): S val =>\n"
    "    recover iftype A <: U8 then S else p end end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: S val = S\n"
    "    Init(true, p)\n"
    "    Caps.to_val(true, p)\n"
    "    Caps.to_val_wider(true, p)\n"
    "    Caps.to_box(true, p)\n"
    "    Caps.to_tag(true, p)\n"
    "    Caps.to_iso(true)\n"
    "    Caps.to_trn(true)\n"
    "    Caps.iso_from_while(true, true)\n"
    "    Caps.iso_from_try(true, true)\n"
    "    Caps.iso_from_break(true)\n"
    "    Caps.three_members(true, true, p)\n"
    "    Caps.tuple_outside(true, p)\n"
    "    Caps.by_default(true, p)\n"
    "    Caps.no_declared_type(true, p)\n"
    "    Caps.discarded(true, p)\n"
    "    Caps.local(true, p)\n"
    "    Caps.non_sendable_arg(true, recover Holder(S) end)\n"
    "    Caps.pointer(true, Pointer[U8])\n"
    "    Caps.alias_member(true, p)\n"
    "    Caps.iso_receiver(Taker, true, p)\n"
    "    Caps.nested_recover(true, p)\n"
    "    Caps.tuple(true, p)\n"
    "    Caps.tuple_box(true, p)\n"
    "    Caps.tuple_tag(true, p)\n"
    "    let g = Control[U8]\n"
    "    g.nested(true, true, p)\n"
    "    g.nested_no_inner_union(true, true, p)\n"
    "    g.from_match(true, p)\n"
    "    g.in_match(true, true, p)\n"
    "    g.from_try(true, p)\n"
    "    g.from_try_then(true, p)\n"
    "    g.before_then(true, p)\n"
    "    g.from_while(true, p)\n"
    "    g.in_while(true, p)\n"
    "    g.from_break(true, p)\n"
    "    g.from_repeat(true, p)\n"
    "    g.from_with(true, p)\n"
    "    g.from_ifdef(p)\n"
    "    g.from_iftype(p)\n"
    "    Control[U16].from_iftype(p)";

  TEST_COMPILE_IR(src);
}

TEST_F(RecoverTest, CantRecover_StructBranches)
{
  const char* struct_error = "a struct can't be a member of a union type";
  const char* bare_error = "a bare type can't be a member of a union type";
  const char* tuple_note = "the value is in a tuple, so only `recover val`";

  // `note` is NULL if the error must not mention the `recover`.
  struct { const char* body; const char* error; const char* note; } cases[] =
  {
    // A branch can't be lifted.
    {"recover iso if c then S else p end end", struct_error,
      "S val can't recover to this capability"},
    {"recover trn if c then S else p end end", struct_error,
      "S val can't recover to this capability"},
    {"recover val if c then i() else p end end", struct_error,
      "S iso can't recover to this capability"},

    // The lifted types still differ.
    {"recover if c then i() else p end end", struct_error,
      "after this `recover`, the type would be (S iso | S val"},
    {"recover val if c then S else S2 end end", struct_error,
      "after this `recover`, the type would be (S val^ | S2 val^)"},
    {"recover val if c then S else None end end", struct_error,
      "after this `recover`, the type would be (S val^ | None val^)"},
    {"recover val match c | d => S | true => p else @{() => None} end end",
      struct_error,
      "after this `recover`, the type would be (S val | @{()} val"},

    // Without a struct in the union, the `recover` isn't used.
    {"recover val if c then @{() => None} else None end end", bare_error,
      NULL},
    {"recover val iftype A <: U8 then @{() => None} else None end end",
      bare_error, NULL},

    // In a tuple, only a recover to val, box or tag lifts the branches.
    {"recover (if c then S else p end, U8(1)) end", struct_error, tuple_note},
    {"recover ref (if c then S else t() end, S) end", struct_error, tuple_note},

    // Another `recover` can't help these, so the tuple isn't mentioned.
    {"recover (if c then S else S2 end, U8(1)) end", struct_error,
      "after this `recover`, the type would be (S iso^ | S2 iso^)"},
    {"recover (if c then S else None end, U8(1)) end", struct_error,
      "after this `recover`, the type would be (S iso^ | None val^)"},
    {"recover iso (if c then S else p end, U8(1)) end", struct_error,
      "S val can't recover to this capability"},

    // The value isn't the result of the `recover`, or an element of a tuple
    // that is.
    {"recover val let y = if c then S else p end; y end", struct_error, NULL},
    {"recover val use_box(if c then S else p end) end", struct_error, NULL},
    {"recover val (if c then S else p end).get() end", struct_error, NULL},
    {"recover val [if c then S else p end] end", struct_error, NULL},
    {"recover val\n"
      "      match if c then S else p end | let x: S box => p else p end\n"
      "    end", struct_error, NULL},
    {"recover val {(c: Bool, p: S val): S box => if c then S else p end} end",
      struct_error, NULL},
    {"while true do\n"
      "      recover val if d then break if c then S else p end end; None end\n"
      "      p\n"
      "    else\n"
      "      p\n"
      "    end", struct_error, NULL}
  };

  for(const auto& test : cases)
  {
    SCOPED_TRACE(test.body);
    std::string src =
      "struct S\n"
      "  new create() => None\n"
      "  fun box get(): U8 => 0\n"
      "struct S2\n"
      "  new create() => None\n"
      "primitive P[A]\n"
      "  fun i(): S iso => recover S end\n"
      "  fun t(): S trn => recover S end\n"
      "  fun use_box(s: S box): U8 => 0\n"
      "  fun f(c: Bool, d: Bool, p: S val) =>\n"
      "    let r = " + std::string(test.body);

    if(test.note != NULL)
    {
      DO(test_expected_error_with_frame(src.c_str(), "ir", test.error,
        test.note));
    } else {
      TEST_ERRORS_1(src.c_str(), test.error);

      for(errormsg_t* e = errors_get_first(opt.check.errors)->frame; e != NULL;
        e = e->frame)
      {
        EXPECT_TRUE(strstr(e->msg, "recover") == NULL) << e->msg;
      }
    }

    TearDown();
    SetUp();
  }
}

TEST_F(RecoverTest, CantRecover_BranchesWithAliasInRecover)
{
  const char* tuple_note = "the value is in a tuple, so only `recover val`";
  const char* alias_note = "S trn! can't recover to this capability";

  struct { const char* body; const char* note; } cases[] =
  {
    // Lifting the branches first would leave a second reference that can write
    // to an iso, or to a val.
    {"recover iso let s = S; (if c then s else t() end, s) end", tuple_note},
    {"recover iso let s = S; (s, if c then s else t() end) end", tuple_note},
    {"recover trn let s = S; (if c then s else t() end, s) end", tuple_note},
    {"recover let s = S; (if c then s else p end, s) end", tuple_note},

    // Code that runs after the branch could keep an alias of its value.
    {"recover iso\n"
      "      let s = S\n"
      "      try\n"
      "        if c then error end\n"
      "        if c then s else t() end\n"
      "      else\n"
      "        s\n"
      "      then\n"
      "        None\n"
      "      end\n"
      "    end", alias_note},
    {"recover iso\n"
      "      let s = S\n"
      "      while c do if c then s else t() end else s end\n"
      "    end", alias_note},
    {"recover iso\n"
      "      let s = S\n"
      "      repeat if c then s else t() end until c end\n"
      "    end", alias_note},
    {"recover iso\n"
      "      let s = S\n"
      "      while true do\n"
      "        with d = D do break if c then s else t() end end\n"
      "      else\n"
      "        s\n"
      "      end\n"
      "    end", alias_note},
    {"recover iso\n"
      "      let s = S\n"
      "      while true do\n"
      "        try\n"
      "          if c then error end\n"
      "          break if c then s else t() end\n"
      "        else\n"
      "          s\n"
      "        then\n"
      "          None\n"
      "        end\n"
      "      else\n"
      "        s\n"
      "      end\n"
      "    end", alias_note},
    {"recover iso\n"
      "      let s = S\n"
      "      with d = D do if c then s else t() end end\n"
      "    end", alias_note}
  };

  for(bool is_struct : {false, true})
  {
    const char* kind = is_struct ? "struct" : "class";
    const char* error = is_struct ?
      "a struct can't be a member of a union type" :
      "can't recover to this capability";

    for(const auto& test : cases)
    {
      SCOPED_TRACE(std::string(kind) + ": " + test.body);
      std::string src = std::string(kind) + " S\n"
        "  new create() => None\n"
        "class D\n"
        "  new ref create() => None\n"
        "  fun dispose() => None\n"
        "primitive P\n"
        "  fun t(): S trn => recover S end\n"
        "  fun f(c: Bool, p: S val) =>\n"
        "    let r = " + test.body;

      if(is_struct)
      {
        DO(test_expected_error_with_frame(src.c_str(), "ir", error,
          test.note));
      } else {
        TEST_ERRORS_1(src.c_str(), error);
      }

      TearDown();
      SetUp();
    }
  }
}

static std::string viewpoint_recover_program(const char* method)
{
  return std::string(
    "class C\n"
    "class D\n"
    "class E\n"
    "class Box[X]\n"
    "  var f: (X | None) = None\n"
    "type View[X: C #any] is val->X\n"
    "type TrnView[X: C #any] is trn->X\n"
    "primitive P\n"
    "  ") + method;
}

// Whether a viewpoint recovers depends on the capability of the whole
// viewpoint, not on that of its right side.
TEST_F(RecoverTest, CanRecover_ViewpointToCapabilityThatFitsTheValue)
{
  const char* methods[] = {
    // A val, or for #send a val or a tag.
    "fun f[A: C iso](s: {(): val->A} val): A val => recover val s() end",
    "fun f[A: C iso](s: {(): val->A} val): A box => recover box s() end",
    "fun f[A: C iso](s: {(): val->A} val): A tag => recover tag s() end",
    "fun f[A: C val](s: {(): iso->A} val): A box => recover box s() end",
    "fun f[A: C #send](s: {(): val->A} val): A tag => recover tag s() end",
    "fun f[A: (C iso | None)](s: {(): val->A} val): A val =>\n"
    "    recover val s() end",
    "fun f[A: C iso](b: Box[A] val): (A val | None) => recover val b.f end",
    "fun f[A: C iso](s: {(): val->(A | D ref)} val): (A val | D val) =>\n"
    "    recover val s() end",
    "fun f[A: C iso](s: {(): val->(A, D ref)} val): (A val, D val) =>\n"
    "    recover val s() end",
    "fun f[A: C iso](s: {(): View[A]} val): A val => recover val s() end",
    "fun f[V: D val, A: C iso](s: {(): V->A} val): A val =>\n"
    "    recover val s() end",

    // A trn.
    "fun f[A: C ref](s: {(): trn->A} val): A trn^ => recover trn s() end",
    "fun f[A: C ref](s: {(): trn->A} val): A ref => recover ref s() end",
    "fun f[A: C trn](s: {(): trn->A} val): A trn^ => recover trn s() end",
    "fun f[A: C trn](s: {(): trn->A} val): A ref => recover ref s() end",
    "fun f[A: (C trn | E ref)](s: {(): trn->A} val): A trn^ =>\n"
    "    recover trn s() end",
    "fun f[A: (C trn | E ref)](s: {(): trn->A} val): A iso^ =>\n"
    "    recover iso s() end",
    "fun f[A: (C trn | E ref)](s: {(): trn->A} val): A iso^ =>\n"
    "    recover s() end",

    // A trn, a val or a box for this->A, and a box for box->A.
    "fun box f[A: C trn](s: {(): this->A} val): A val => recover val s() end",
    "fun f[A: (C trn | C ref)](s: {(): box->A} val): A val =>\n"
    "    recover val s() end",
    "fun f[A: (C trn | None)](s: {(): box->A} val): A val =>\n"
    "    recover s() end",

    // It can be any capability, so a bare recover doesn't change it.
    "fun f[A: C #any](s: {(): box->A} val): box->A => recover s() end",
    "fun f[A: (C iso | C ref)](s: {(): box->A} val): box->A =>\n"
    "    recover s() end",

    // Both elements can be a val, and a val fits beside an iso.
    "fun f[A: C iso](s: {(): val->A} val): (A val, C val) =>\n"
    "    recover val (s(), C) end",
    "fun f[A: C iso](s: {(): val->A} val): (val->A, C iso^) =>\n"
    "    recover (s(), C) end",

    // Only the first element changes.
    "fun f[A: C ref](s: {(): (trn->A, C iso^)} val): (A trn^, C trn^) =>\n"
    "    recover trn s() end",
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_COMPILE(viewpoint_recover_program(method).c_str());
  }
}

TEST_F(RecoverTest, CantRecover_ViewpointToCapabilityThatDoesntFitTheValue)
{
  const char* recover = "can't recover to this capability";
  const char* body = "function body isn't the result type";

  const struct
  {
    const char* method;
    const char* error;
  } programs[] = {
    // An iso that isn't ephemeral: code outside of the block can hold it.
    {"fun f[A: C ref](s: {(): iso->A} val): A val => recover val s() end",
      recover},
    {"fun f[A: C trn](s: {(): iso->A} val): A ref => recover ref s() end",
      recover},

    // A val.
    {"fun f[A: C iso](s: {(): val->A} val): A ref => recover ref s() end",
      recover},
    {"fun f[A: C iso](s: {(): val->A} val): A trn^ => recover trn s() end",
      recover},

    // A tag, or a tag for some type arguments or receivers.
    {"fun f[A: C iso](s: {(): box->A} val): A val => recover val s() end",
      recover},
    {"fun f[A: C #send](s: {(): val->A} val): A val => recover val s() end",
      recover},
    {"fun box f[A: C iso](s: {(): this->A} val): A val =>\n"
      "    recover val s() end", recover},

    {"fun f[A: C iso](s: {(): val->box->A} val): A val =>\n"
      "    recover val s() end", recover},

    // The result has exactly the written capability.
    {"fun f[A: C ref](s: {(): val->A} val): A val => recover box s() end",
      body},
    {"fun box f(s: {(): this->C ref} val): this->C box =>\n"
      "    recover box s() end", body},
    {"fun f[A: C ref](s: {(): trn->A} val): A trn => recover ref s() end",
      body},

    // The elements can be the same object, so only one of them can become a
    // trn, and a non-sendable viewpoint kept unchanged can alias the iso.
    {"fun f[A: C ref](s: {(): (trn->A, C ref)} val): (A trn^, C trn^) =>\n"
      "    recover trn s() end", recover},
    {"fun f[A: C #any](s: {(): (box->A, C ref)} val): (box->A, C iso^) =>\n"
      "    recover s() end", recover},
    {"fun f[A: C #any](s: {(): (TrnView[A]!, C ref)} val): (A tag, C iso^) =>\n"
      "    recover s() end", recover},
  };

  for(const auto& p : programs)
  {
    SCOPED_TRACE(p.method);
    TearDown();
    SetUp();
    TEST_ERRORS_1(viewpoint_recover_program(p.method).c_str(), p.error);
  }
}

// The type of the parameter is an intersection of what the methods of a union
// take. If a method names a type parameter in it, the members only become the
// same type, or a val and a box of one, with the type argument.
TEST_F(RecoverTest, CanRecover_StructBranchesForAJoinedParameter)
{
  const struct { const char* v; const char* w; const char* arg; } rows[] =
  {
    {"B[A] val", "B[U8] val", "if c then B[U8] else p end"},
    {"B[A] val", "B[U8] box", "if c then B[U8] else p end"},
    {"B[A] box", "B[U8] val", "if c then p else B[U8] end"},
    {"B[A] val", "B[U8] tag", "if c then B[U8] else p end"},
    {"B[A] val", "B[U8] val", "match c | true => B[U8] else p end"},
    {"B[A] val", "B[U8] val", "iftype Z <: U8 then B[U8] else p end"},
    {"B[A] val", "B[U8] box", "iftype Z <: U8 then p else B[U8] end"},

    // These don't need the types to be combined.
    {"B[A] val", "B[A] val", "if c then B[U8] else p end"},
    {"B[A] iso", "B[U8] val", "if c then B[U8] else recover B[U8] end end"},
    {"B[A] val", "B[U8] val", "B[U8]"}
  };

  for(const auto& row : rows)
  {
    for(const char* kind : {"struct", "class"})
    {
      for(const char* u : {"(V | W)", "(W | V)"})
      {
        for(const char* typearg : {"", "[U8]"})
        {
          std::string src = std::string(kind) + " B[T]\n"
            "  new create() => None\n"
            "primitive V\n"
            "  fun f[A](x: A, y: " + row.v + ") => None\n"
            "primitive W\n"
            "  fun f[A](x: A, y: " + row.w + ") => None\n"
            "primitive P\n"
            "  fun g[Z: Any val](u: " + u + ", c: Bool, p: B[U8] val) =>\n"
            "    u.f" + typearg + "(U8(1), " + row.arg + ")\n"
            "actor Main\n"
            "  new create(env: Env) =>\n"
            "    P.g[U8](V, true, recover B[U8] end)\n";
          SCOPED_TRACE(src);
          TearDown();
          SetUp();
          TEST_COMPILE_IR(src.c_str());
        }
      }
    }
  }
}

TEST_F(RecoverTest, CanRecover_StructBranchesForJoinedAlias)
{
  const struct
  {
    const char* kind;
    const char* v;
    const char* w;
    const char* arg;
  } rows[] =
  {
    {"struct", "AliasB[A]", "B[U8] box", "if c then B[U8] else p end"},
    {"struct", "AliasB[A]", "B[U8] box",
      "match c | true => B[U8] else p end"},
    {"struct", "AliasB[A]", "B[U8] box",
      "iftype Z <: U8 then B[U8] else p end"},
    {"class", "AliasB[A]", "B[U8] box", "if c then B[U8] else p end"}
  };

  for(const auto& row : rows)
  {
    for(const char* u : {"(V | W)", "(W | V)"})
    {
      for(const char* typearg : {"", "[U8]"})
      {
        std::string src = std::string(row.kind) +
          " B[T]\n"
          "  new create() => None\n"
          "type AliasB[T] is B[T] val\n"
          "primitive V\n"
          "  fun f[A](x: A, y: " + std::string(row.v) + ") => None\n"
          "primitive W\n"
          "  fun f[A](x: A, y: " + std::string(row.w) + ") => None\n"
          "primitive P\n"
          "  fun g[Z: Any val](u: " + u + ", c: Bool, p: B[U8] val) =>\n"
          "    u.f" + typearg + "(U8(1), " + row.arg + ")\n"
          "actor Main\n"
          "  new create(env: Env) =>\n"
          "    P.g[U8](V, true, recover B[U8] end)\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        TEST_COMPILE_IR(src.c_str());
      }
    }
  }

  // Negative: an unrecoverable struct constructor still fails with an alias
  // combined target.
  {
    const char* src =
      "class R\n"
      "struct B[T]\n"
      "  new create() => None\n"
      "  new keep(r: R) => None\n"
      "type AliasB[T] is B[T] val\n"
      "primitive V\n"
      "  fun f[A](x: A, y: AliasB[A]) => None\n"
      "primitive W\n"
      "  fun f[A](x: A, y: B[U8] box) => None\n"
      "primitive P\n"
      "  fun g(u: (V | W), c: Bool, p: B[U8] val, r: R) =>\n"
      "    u.f[U8](U8(1), if c then B[U8].keep(r) else p end)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "a struct can't be a member of a union type");
  }
}

TEST_F(RecoverTest, CanRecover_StructBranchesForAnyFormOfJoinedCall)
{
  for(const char* call : {
    "u.f[U8](U8(1), if c then B[U8] else p end)",
    "u.f(U8(1), if c then B[U8] else p end)",
    "u.f[U8](where x = U8(1), y = if c then B[U8] else p end)",
    "u.f(where y = if c then B[U8] else p end, x = U8(1))",
    "u.>f[U8](U8(1), if c then B[U8] else p end)",
    "u.f[U8](U8(1), if c then iftype Z <: U8 then B[U8] else p end "
      "else p end)"})
  {
    std::string src = std::string("struct B[T]\n"
      "  new create() => None\n"
      "primitive V\n"
      "  fun f[A](x: A, y: B[A] val) => None\n"
      "primitive W\n"
      "  fun f[A](x: A, y: B[U8] box) => None\n"
      "primitive X\n"
      "  fun f[A](x: A, y: B[A] box) => None\n"
      "primitive P\n"
      "  fun g[Z: Any val](u: (V | W | X), c: Bool, p: B[U8] val) =>\n"
      "    ") + call + "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.g[U8](V, true, recover B[U8] end)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE_IR(src.c_str());
  }
}

TEST_F(RecoverTest, CantRecover_StructBranchesForAJoinedParameter)
{
  const char* struct_error = "a struct can't be a member of a union type";

  const struct { const char* w; const char* typearg; const char* arg; } rows[] =
  {
    // The struct can keep the R, which isn't sendable.
    {"B[U8] val", "[U8]", "if c then B[U8].keep(r) else p end"},
    {"B[U8] box", "[U8]", "if c then B[U8].keep(r) else p end"},
    {"B[U8] box", "", "if c then B[U8].keep(r) else p end"},
    {"B[U8] val", "[U8]", "iftype Z <: U8 then B[U8].keep(r) else p end"},
    // No value is a B[U8] and a B[U16].
    {"B[U16] val", "[U8]", "if c then B[U8] else p end"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("class R\n"
      "struct B[T]\n"
      "  new create() => None\n"
      "  new keep(r: R) => None\n"
      "primitive V\n"
      "  fun f[A](x: A, y: B[A] val) => None\n"
      "primitive W\n"
      "  fun f[A](x: A, y: ") + row.w + ") => None\n"
      "primitive P\n"
      "  fun g[Z: Any val](u: (V | W), c: Bool, p: B[U8] val, r: R) =>\n"
      "    u.f" + row.typearg + "(U8(1), " + row.arg + ")\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), struct_error);
  }
}

TEST_F(RecoverTest, Recover_ExplicitStripsSendableViewpoint)
{
  const char* src =
    "class Cell\n"
    "class Boxed\n"
    "  var cell: Cell iso = recover Cell end\n"
    "  var ro: Cell val = recover Cell end\n"
    "type IsoView[T: Boxed #any*] is T->Cell iso\n"
    "class Inv[X: Any #any*]\n"
    "  new create() => None\n"
    "primitive Helper\n"
    "  fun inv[X: Any #any*](x: X): Inv[X] => Inv[X]\n"
    "primitive P\n"
    "  fun strip_iso_mixed[T: Boxed #any*](make: {(): T} val) =>\n"
    "    iftype T <: (Boxed iso^ | Boxed iso) then\n"
    "      let r_mixed = recover iso make().cell end\n"
    "      let r_mixed_kept = recover make().cell end\n"
    "      let exact: Inv[Cell iso!] =\n"
    "        Helper.inv(recover iso make().cell end)\n"
    "      let exact_kept: Inv[IsoView[T]!] =\n"
    "        Helper.inv(recover make().cell end)\n"
    "    end\n"
    "  fun strip_iso_trn[T: Boxed #any](make: {(): T} val) =>\n"
    "    iftype T <: (Boxed iso | Boxed trn) then\n"
    "      let r_trn_iso = recover iso make().cell end\n"
    "      let r_trn_tag = recover tag make().cell end\n"
    "      let r_trn_kept = recover make().cell end\n"
    "    end\n"
    "  fun strip_val[A: Cell iso](s: {(): val->A} val) =>\n"
    "    let r_val = recover val s() end\n"
    "    let r_val_kept = recover s() end\n"
    "  fun strip_iso_ephemeral[T: Boxed #any*](make: {(): T} val) =>\n"
    "    iftype T <: Boxed iso^ then\n"
    "      let r_e_iso = recover iso make().cell end\n"
    "      let r_e_trn: Cell trn = recover trn make().cell end\n"
    "      let r_e_ref: Cell ref = recover ref make().cell end\n"
    "      let r_e_val = recover val make().cell end\n"
    "      let r_e_box: Cell box = recover box make().cell end\n"
    "      let r_e_tag: Cell tag = recover tag make().cell end\n"
    "      let exact_e_iso: Inv[Cell iso] =\n"
    "        Helper.inv(recover iso make().cell end)\n"
    "      let exact_e_val: Inv[Cell val] =\n"
    "        Helper.inv(recover val make().cell end)\n"
    "      let r_e_tup: (Cell iso, Cell iso) =\n"
    "        recover iso\n"
    "          let c: Cell ref = Cell\n"
    "          (make().cell, c)\n"
    "        end\n"
    "    end\n"
    "  fun default_keeps_aliased_iso(x: Cell iso!) =>\n"
    "    let r_iso_aliased = recover x end\n"
    "    let exact_iso_aliased: Inv[Cell iso!] = Helper.inv(recover x end)\n";

  TEST_COMPILE(src);
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("r_mixed")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("r_mixed_kept")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("r_trn_iso")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("r_trn_tag")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("r_trn_kept")));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(type_of("r_val")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("r_val_kept")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("r_e_iso")));
  ASSERT_EQ(TK_ISO, type_cap(type_of("r_e_iso")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("r_e_val")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("r_e_val")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("r_iso_aliased")));
  ASSERT_EQ(TK_ISO, type_cap(type_of("r_iso_aliased")));
  ASSERT_EQ(TK_ALIASED, type_eph(type_of("r_iso_aliased")));
}

TEST_F(RecoverTest, CantRecover_ExplicitSendableViewpointRejectsInvalidCases)
{
  // Default recover keeps a sendable viewpoint unchanged rather than stripping
  // its origin, so T->Cell iso (which can be Cell iso^ when T is Boxed iso^)
  // does not match Inv[Cell iso!].
  const char* default_keeps =
    "class Cell\n"
    "class Boxed\n"
    "  var cell: Cell iso = recover Cell end\n"
    "class Inv[X: Any #any*]\n"
    "  new create() => None\n"
    "primitive Helper\n"
    "  fun inv[X: Any #any*](x: X): Inv[X] => Inv[X]\n"
    "primitive P\n"
    "  fun f[T: Boxed #any*](make: {(): T} val) =>\n"
    "    iftype T <: (Boxed iso^ | Boxed iso) then\n"
    "      let exact: Inv[Cell iso!] = Helper.inv(recover make().cell end)\n"
    "    end\n";

  TEST_ERRORS_1(default_keeps,
    "right side must be a subtype of left side");

  // When T can be box, T->Cell iso can be tag and cannot recover to iso.
  const char* maybe_tag =
    "class Cell\n"
    "class Boxed\n"
    "  var cell: Cell iso = recover Cell end\n"
    "primitive P\n"
    "  fun f[T: Boxed #any](make: {(): T} val): Cell iso =>\n"
    "    iftype T <: (Boxed iso | Boxed box) then\n"
    "      recover iso make().cell end\n"
    "    else\n"
    "      recover Cell end\n"
    "    end\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(maybe_tag, "can't recover to this capability");

  // Non-ephemeral iso cannot recover to val.
  const char* aliased_iso_to_val =
    "class Cell\n"
    "class Boxed\n"
    "  var cell: Cell iso = recover Cell end\n"
    "primitive P\n"
    "  fun f[T: Boxed #any](make: {(): T} val): Cell val =>\n"
    "    iftype T <: (Boxed iso | Boxed trn) then\n"
    "      recover val make().cell end\n"
    "    else\n"
    "      recover Cell end\n"
    "    end\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(aliased_iso_to_val, "can't recover to this capability");
}

TEST_F(RecoverTest, Recover_DefaultKeepsAliasedNonSendableTagLubViewpoint)
{
  const char* ok =
    "class C\n"
    "class Inv[X]\n"
    "  new create() => None\n"
    "type TrnView[X: C #any] is trn->X\n"
    "primitive Helper\n"
    "  fun inv[X](x: X): Inv[X] => Inv[X]\n"
    "primitive P\n"
    "  fun standalone[A: C #any](s: {(): TrnView[A]!} val) =>\n"
    "    let r = recover s() end\n"
    "    let exact: Inv[TrnView[A]!] = Helper.inv(r)\n"
    "  fun beside_sendable[A: C #any](s: {(): (TrnView[A]!, U8)} val):\n"
    "    (TrnView[A]!, U8)\n"
    "  =>\n"
    "    recover s() end\n"
    "  fun two_kept[A: C #any, B: C #any](\n"
    "    s: {(): (TrnView[A]!, TrnView[B]!)} val):\n"
    "    (TrnView[A]!, TrnView[B]!)\n"
    "  =>\n"
    "    recover s() end\n"
    "  fun explicit_tag[A: C #any](s: {(): (TrnView[A]!, C ref)} val):\n"
    "    (A tag, C tag)\n"
    "  =>\n"
    "    recover tag s() end\n";

  TEST_COMPILE(ok);

  const char* bad_methods[] = {
    // Lifted mutable element before a kept non-sendable viewpoint.
    "fun f[A: C #any](s: {(): (C ref, TrnView[A]!)} val): (C iso^, A tag) =>\n"
    "    recover s() end",
    // Kept non-sendable viewpoint beside a lifted readable element.
    "fun f[A: C #any](s: {(): (TrnView[A]!, C box)} val):\n"
    "    (TrnView[A]!, C val)\n"
    "  =>\n"
    "    recover s() end",
  };

  for(const char* method : bad_methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_ERRORS_1(viewpoint_recover_program(method).c_str(),
      "can't recover to this capability");
  }
}

TEST_F(RecoverTest, Recover_IntersectionAsSingleTupleElement)
{
  const char* ok =
    "trait I1\n"
    "trait I2\n"
    "trait I3\n"
    "trait I4\n"
    "class Impl is (I1 & I2 & I3 & I4)\n"
    "class Cell\n"
    "class Boxed\n"
    "primitive P\n"
    "  fun single_isect(): ((I1 iso^ & I2 iso^), U8) =>\n"
    "    recover\n"
    "      let x: (I1 ref & I2 ref) = Impl\n"
    "      (x, U8(1))\n"
    "    end\n"
    "  fun reversed_order(): (U8, (I1 iso^ & I2 iso^)) =>\n"
    "    recover\n"
    "      let x: (I1 ref & I2 ref) = Impl\n"
    "      (U8(1), x)\n"
    "    end\n"
    "  fun explicit_iso(z: Cell iso): ((I1 iso^ & I2 iso^), Cell iso^) =>\n"
    "    recover iso\n"
    "      let x: (I1 ref & I2 ref) = Impl\n"
    "      (x, consume z)\n"
    "    end\n"
    "  fun nested_isect(): (((I1 iso^ & I2 iso^) & I3 iso^), U8) =>\n"
    "    recover\n"
    "      let x: ((I1 ref & I2 ref) & I3 ref) = Impl\n"
    "      (x, U8(1))\n"
    "    end\n"
    "  fun beside_sendable_isect(y: (I1 val & I2 val)):\n"
    "    ((I1 iso^ & I2 iso^), (I1 val & I2 val))\n"
    "  =>\n"
    "    recover\n"
    "      let x: (I1 ref & I2 ref) = Impl\n"
    "      (x, y)\n"
    "    end\n"
    "  fun two_readable_isects(): ((I1 val & I2 val), (I3 val & I4 val)) =>\n"
    "    recover\n"
    "      let x: (I1 box & I2 box) = Impl\n"
    "      let y: (I3 box & I4 box) = Impl\n"
    "      (x, y)\n"
    "    end\n"
    "  fun viewpoint_isect_tuple[T: Boxed ref](\n"
    "    s: {(): ((T->I1 ref & T->I2 ref), U8)} val):\n"
    "    ((I1 iso^ & I2 iso^), U8)\n"
    "  =>\n"
    "    recover s() end\n";

  TEST_COMPILE(ok);

  const char* bad_cases[] = {
    // Mutable intersection beside another mutable element.
    "trait I1\n"
    "trait I2\n"
    "class Impl is (I1 & I2)\n"
    "class Cell\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    recover\n"
    "      let x: (I1 ref & I2 ref) = Impl\n"
    "      let y: Cell ref = Cell\n"
    "      (x, y)\n"
    "    end\n",
    // Two mutable intersections in one tuple.
    "trait I1\n"
    "trait I2\n"
    "trait I3\n"
    "trait I4\n"
    "class Impl is (I1 & I2 & I3 & I4)\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    recover\n"
    "      let x: (I1 ref & I2 ref) = Impl\n"
    "      let y: (I3 ref & I4 ref) = Impl\n"
    "      (x, y)\n"
    "    end\n",
    // Readable intersection beside mutable element.
    "trait I1\n"
    "trait I2\n"
    "class Impl is (I1 & I2)\n"
    "class Cell\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    recover\n"
    "      let x: (I1 box & I2 box) = Impl\n"
    "      let y: Cell ref = Cell\n"
    "      (x, y)\n"
    "    end\n",
    // Viewpoint intersection beside mutable element.
    "trait I1\n"
    "trait I2\n"
    "class Cell\n"
    "class Boxed\n"
    "primitive P\n"
    "  fun f[T: Boxed ref](\n"
    "    s: {(): ((T->I1 ref & T->I2 ref), Cell ref)} val)\n"
    "  =>\n"
    "    recover s() end\n",
  };

  for(const char* src : bad_cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "can't recover to this capability");
  }
}

TEST_F(RecoverTest, Recover_ViewpointIntersectionUniformRecovery)
{
  const char* ok =
    "trait I1\n"
    "trait I2\n"
    "trait I3\n"
    "trait I4\n"
    "class Cell\n"
    "class Impl is (I1 & I2 & I3 & I4)\n"
    "class Boxed\n"
    "  var both_iso: (I1 iso & I2 iso) = recover Impl end\n"
    "  var both_trn: (I1 trn & I2 trn) = recover trn Impl end\n"
    "type IsoI1[T: Boxed #any*] is T->I1 iso\n"
    "type IsoI2[T: Boxed #any*] is T->I2 iso\n"
    "type ViewI1[T: Boxed #read] is T->I1 ref\n"
    "type BothView[T: Boxed #read] is T->(I1 ref & I2 ref)\n"
    "type ReadBox is Boxed box\n"
    "type OrigView[X: Boxed #read, A: I1 #any] is X->A\n"
    "class Inv[X: Any #any*]\n"
    "  new create() => None\n"
    "primitive Helper\n"
    "  fun inv[X: Any #any*](x: X): Inv[X] => Inv[X]\n"
    "primitive P\n"
    "  fun strip_sendable_isect_mixed[T: Boxed #any*](make: {(): T} val) =>\n"
    "    iftype T <: (Boxed iso^ | Boxed iso) then\n"
    "      let r_isect_stripped = recover iso make().both_iso end\n"
    "      let r_isect_kept = recover make().both_iso end\n"
    "      let exact: Inv[(I1 iso! & I2 iso!)] =\n"
    "        Helper.inv(recover iso make().both_iso end)\n"
    "      let exact_kept: Inv[(IsoI1[T]! & IsoI2[T]!)] =\n"
    "        Helper.inv(recover make().both_iso end)\n"
    "    end\n"
    "  fun strip_sendable_isect[T: Boxed #any](make: {(): T} val) =>\n"
    "    iftype T <: (Boxed iso | Boxed trn) then\n"
    "      let r_isect_trn = recover iso make().both_iso end\n"
    "      let r_isect_trn_kept = recover make().both_iso end\n"
    "    end\n"
    "  fun combined_lub[T: Boxed #any](make: {(): T} val) =>\n"
    "    iftype T <: (Boxed ref | Boxed trn) then\n"
    "      let r: (I1 val & I2 val) =\n"
    "        recover let b = make().both_trn; b end\n"
    "      let bx: (I1 box & I2 box) =\n"
    "        recover box let y = make().both_trn; y end\n"
    "      let t: (I1 tag & I2 tag) =\n"
    "        recover tag let y = make().both_trn; y end\n"
    "    end\n"
    "  fun combined_lub_in_tuple[T: Boxed #any](make: {(): T} val):\n"
    "    ((I1 val & I2 val), Cell val)\n"
    "  =>\n"
    "    iftype T <: (Boxed ref | Boxed trn) then\n"
    "      recover\n"
    "        let b = make().both_trn\n"
    "        let c: Cell box = Cell\n"
    "        (b, c)\n"
    "      end\n"
    "    else\n"
    "      recover (recover_dummy(), Cell) end\n"
    "    end\n"
    "  fun aliased_viewpoint_isect[T: Boxed #read](\n"
    "    s: {(): (ViewI1[T] & T->I2 ref)} val): (I1 val & I2 val)\n"
    "  =>\n"
    "    recover s() end\n"
    "  fun aliased_isect_member_first[T: Boxed #read](\n"
    "    s: {(): (BothView[T] & BothView[T] & T->I3 ref)} val)\n"
    "  =>\n"
    "    let r_open_isect: ((I1 val & I2 val) & (I1 val & I2 val) & I3 val) =\n"
    "      recover s() end\n"
    "  fun aliased_isect_member_second[T: Boxed #read](\n"
    "    s: {(): (T->I3 ref & BothView[T])} val)\n"
    "  =>\n"
    "    let r_prefix_open: (I3 val & (I1 val & I2 val)) = recover s() end\n"
    "  fun mixed_non_viewpoint_isect[T: Boxed ref](\n"
    "    s: {(): (I1 ref & T->I2 ref)} val): (I1 iso^ & I2 iso^)\n"
    "  =>\n"
    "    recover s() end\n"
    "  fun mixed_non_viewpoint_isect_box[T: Boxed box](\n"
    "    s: {(): (I1 box & T->I2 ref)} val): (I1 val & I2 val)\n"
    "  =>\n"
    "    recover s() end\n"
    "  fun keep_unchanged_aliased_arrow[A: I1 #any](\n"
    "    s: {(): OrigView[ReadBox, A]} val)\n"
    "  =>\n"
    "    let r_open_kept = recover s() end\n"
    "    let exact_open_kept: Inv[OrigView[ReadBox, A]] =\n"
    "      Helper.inv(recover s() end)\n"
    "  fun recover_dummy(): (I1 val & I2 val) => Dummy\n"
    "primitive Dummy is (I1 & I2)\n";

  TEST_COMPILE(ok);
  ast_t* stripped = type_of("r_isect_stripped");
  ASSERT_EQ(TK_ISECTTYPE, ast_id(stripped));
  ASSERT_EQ(TK_NOMINAL, ast_id(ast_child(stripped)));
  ast_t* kept = type_of("r_isect_kept");
  ASSERT_EQ(TK_ISECTTYPE, ast_id(kept));
  ASSERT_EQ(TK_ARROW, ast_id(ast_child(kept)));
  ast_t* stripped_trn = type_of("r_isect_trn");
  ASSERT_EQ(TK_ISECTTYPE, ast_id(stripped_trn));
  ASSERT_EQ(TK_NOMINAL, ast_id(ast_child(stripped_trn)));
  ast_t* kept_trn = type_of("r_isect_trn_kept");
  ASSERT_EQ(TK_ISECTTYPE, ast_id(kept_trn));
  ASSERT_EQ(TK_ARROW, ast_id(ast_child(kept_trn)));
  ast_t* open_kept = type_of("r_open_kept");
  ASSERT_EQ(TK_ARROW, ast_id(open_kept));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(open_kept)));

  const char* bad_cases[] = {
    "trait I1\n"
    "trait I2\n"
    "class Impl is (I1 & I2)\n"
    "class Boxed\n"
    "  var both_trn: (I1 trn & I2 trn) = recover trn Impl end\n"
    "primitive P\n"
    "  fun f[T: Boxed #any](make: {(): T} val) =>\n"
    "    iftype T <: (Boxed ref | Boxed trn) then\n"
    "      recover iso let b = make().both_trn; b end\n"
    "    end\n",
    "trait I1\n"
    "trait I2\n"
    "class Cell\n"
    "class Impl is (I1 & I2)\n"
    "class Boxed\n"
    "  var both_trn: (I1 trn & I2 trn) = recover trn Impl end\n"
    "primitive P\n"
    "  fun f[T: Boxed #any](make: {(): T} val) =>\n"
    "    iftype T <: (Boxed ref | Boxed trn) then\n"
    "      recover\n"
    "        let b = make().both_trn\n"
    "        let c: Cell ref = Cell\n"
    "        (b, c)\n"
    "      end\n"
    "    end\n",
    // Non-sendable viewpoint intersection with LUB tag beside a lifted mutable.
    "trait I1\n"
    "trait I2\n"
    "class Cell\n"
    "class Impl is (I1 & I2)\n"
    "class Boxed\n"
    "  var both_trn: (I1 trn & I2 trn) = recover trn Impl end\n"
    "primitive P\n"
    "  fun f[T: Boxed #any](make: {(): T} val) =>\n"
    "    iftype T <: (Boxed iso | Boxed ref) then\n"
    "      recover\n"
    "        let b = make().both_trn\n"
    "        let c: Cell ref = Cell\n"
    "        (b, c)\n"
    "      end\n"
    "    end\n",
    "trait I1\n"
    "trait I2\n"
    "class Boxed\n"
    "primitive P\n"
    "  fun f[T: Boxed box](s: {(): (I1 box & T->I2 ref)} val) =>\n"
    "    recover iso s() end\n",
  };

  for(const char* src : bad_cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "can't recover to this capability");
  }
}

TEST_F(RecoverTest, Recover_TupleTargetLiftChecks)
{
  const char* ok =
    "class Boxed\n"
    "primitive P\n"
    "  // Recoveries that do not lift to iso^ or trn^ succeed for a\n"
    "  // tuple-capable viewpoint target.\n"
    "  fun non_unique_recoveries[A: Any ref](s: {(): trn->A} val) =>\n"
    "    let r_val: A val = recover val s() end\n"
    "    let r_box: A box = recover box s() end\n"
    "    let r_tag: A tag = recover tag s() end\n"
    "    let r_ref: A ref = recover ref s() end\n"
    "  fun dead_tuple_target[T: Boxed #read, A: Any ref](\n"
    "    s: {(): T->A} val)\n"
    "  =>\n"
    "    iftype T <: Boxed iso then\n"
    "      let r: A iso = recover iso s() end\n"
    "    end\n"
    "  fun dead_direct_tuple_target[A: Any ref](s: {(): A} val) =>\n"
    "    iftype A <: Any val then\n"
    "      let r: A iso = recover iso s() end\n"
    "    end\n"
    "  fun dead_direct_linked_tuple_target[A: Any ref, B: A](\n"
    "    s: {(): B} val)\n"
    "  =>\n"
    "    iftype A <: Any val then\n"
    "      let r: B iso = recover iso s() end\n"
    "    end\n";

  TEST_COMPILE(ok);

  const char* bad_cases[] = {
    // Lifting trn->A or direct A to iso^ or trn^ fails when A can instantiate
    // to a tuple.
    "primitive P\n"
    "  fun f[A: Any ref](s: {(): trn->A} val) =>\n"
    "    recover s() end\n",
    "primitive P\n"
    "  fun f[A: Any ref](s: {(): trn->A} val) =>\n"
    "    recover iso s() end\n",
    "primitive P\n"
    "  fun f[A: Any ref](s: {(): trn->A} val) =>\n"
    "    recover trn s() end\n",
    "primitive P\n"
    "  fun f[A: Any ref](s: {(): A} val) =>\n"
    "    recover s() end\n",
    "primitive P\n"
    "  fun f[A: Any ref](s: {(): A} val) =>\n"
    "    recover iso s() end\n",
    "primitive P\n"
    "  fun f[A: Any ref](s: {(): A} val) =>\n"
    "    recover trn s() end\n",
    "primitive P\n"
    "  fun f[A: Any trn](s: {(): A} val) =>\n"
    "    recover iso s() end\n",
    "primitive P\n"
    "  fun f[A: Any trn](s: {(): A} val) =>\n"
    "    recover trn s() end\n",
  };

  for(const char* src : bad_cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "can't recover to this capability");
  }
}

TEST_F(RecoverTest, Recover_CorrelatedViewpoints)
{
  const char* ok =
    "class Cell\n"
    "class Boxed[X]\n"
    "  var f: X\n"
    "  new create(f': X) => f = consume f'\n"
    "  fun box aliased(): this->X! => f\n"
    "  fun box eph(): this->X^ ? => error\n"
    "class Pair[X, Y]\n"
    "  var p: (X, Y)\n"
    "  new create(p': (X, Y)) => p = consume p'\n"
    "type AliasTo[X] is X\n"
    "primitive P\n"
    "  // Correlated T^->T gives iso^->iso = iso^ and ref->ref = ref (LUB\n"
    "  // ref; uncorrelated includes ref->iso = iso, LUB tag).\n"
    "  fun corr_self_iso[T: Boxed[T] #any](make: {(): T^} val) =>\n"
    "    iftype T <: (Boxed[T] iso | Boxed[T] ref) then\n"
    "      let r: T iso = recover iso (make()).f end\n"
    "    end\n"
    "  // Correlated T^->T over (iso | box) gives iso^ and box (LUB box;\n"
    "  // uncorrelated includes box->iso = tag).\n"
    "  fun corr_self_val[T: Boxed[T] #any](make: {(): T^} val) =>\n"
    "    iftype T <: (Boxed[T] iso | Boxed[T] box) then\n"
    "      let r: T val = recover val (make()).f end\n"
    "    end\n"
    "  fun corr_declared_link[T: Boxed[A] #any, A: T](make: {(): T^} val) =>\n"
    "    iftype T <: (Boxed[A] iso | Boxed[A] ref) then\n"
    "      let r: A iso = recover iso (make()).f end\n"
    "    end\n"
    "  fun corr_iftype_link[T: Boxed[A] #any, A: Any #any](\n"
    "    make: {(): T^} val)\n"
    "  =>\n"
    "    iftype T <: (Boxed[A] iso | Boxed[A] box) then\n"
    "      iftype A <: T then\n"
    "        let r: A val = recover val (make()).f end\n"
    "      end\n"
    "    end\n"
    "  fun corr_sibling_only[T: Pair[Cell ref, T] #any](\n"
    "    make: {(): T^} val)\n"
    "  =>\n"
    "    iftype T <: (Pair[Cell ref, T] iso | Pair[Cell ref, T] ref) then\n"
    "      let r: Cell iso = recover iso (make()).p._1 end\n"
    "    end\n"
    "  fun corr_right_and_sibling[A: Cell #any, B: A](\n"
    "    make: {(): Pair[A, B] iso^} val)\n"
    "  =>\n"
    "    iftype A <: (Cell ref | Cell val) then\n"
    "      let r: A val = recover val let x = (make()).p._1; x end\n"
    "    end\n"
    "  fun corr_diff_start_cap[T: Boxed[T] #any](make: {(): T^} val) =>\n"
    "    iftype T <: Boxed[T] #read then\n"
    "      let r: T val = recover val (make()).f end\n"
    "    end\n"
    "  fun corr_through_alias[T: Boxed[AliasTo[T]] #any](\n"
    "    make: {(): T^} val)\n"
    "  =>\n"
    "    iftype T <: (Boxed[AliasTo[T]] iso | Boxed[AliasTo[T]] box) then\n"
    "      let r: T val = recover val (make()).f end\n"
    "    end\n"
    "  fun corr_aliased[T: Boxed[T] #any](make: {(): T^} val) =>\n"
    "    iftype T <: (Boxed[T] trn | Boxed[T] ref) then\n"
    "      let r: T val = recover val let y = (make()).f; y end\n"
    "    end\n"
    "  // T->A! with A narrowed to iso has A! = tag, so only tag succeeds.\n"
    "  fun corr_aliased_narrowed_tag[T: Boxed[A] #any, A: T](\n"
    "    make: {(): T} val)\n"
    "  =>\n"
    "    iftype T <: (Boxed[A] iso | Boxed[A] ref) then\n"
    "      iftype A <: Boxed[A] iso then\n"
    "        let r: A tag = recover tag (make()).aliased() end\n"
    "      end\n"
    "    end\n"
    "  fun corr_self_aliased_tag[T: Boxed[T] #any](\n"
    "    make: {(): T^} val)\n"
    "  =>\n"
    "    iftype T <: (Boxed[T] iso | Boxed[T] ref) then\n"
    "      let r: T tag = recover tag (make()).aliased() end\n"
    "    end\n"
    "  // T^->A^ with T in (iso | ref) and A narrowed to iso: paired with the\n"
    "  // val-narrowed negative case below so empty splits cannot pass.\n"
    "  fun corr_ephemeral_narrowed[T: Boxed[A] #any, A: T](\n"
    "    make: {(): T^} val) ?\n"
    "  =>\n"
    "    iftype T <: (Boxed[A] iso | Boxed[A] ref) then\n"
    "      iftype A <: Boxed[A] iso then\n"
    "        let r_iso: A iso = recover iso (make()).eph()? end\n"
    "        let r_val: A val = recover val (make()).eph()? end\n"
    "      end\n"
    "    end\n"
    "  // Wider T from outer scope precedes narrowed T inside iftype.\n"
    "  fun corr_wider_left_narrower_right[T: Boxed[T] #any](\n"
    "    make: {(): T^} val)\n"
    "  =>\n"
    "    let outer_mk = make\n"
    "    iftype T <: (Boxed[T] iso | Boxed[T] box) then\n"
    "      let r: T val = recover val (outer_mk()).f end\n"
    "    end\n"
    "primitive Prim\n"
    "  fun box prim_val[T: Boxed[this->Cell ref] iso](\n"
    "    make: {(): T^} val): Cell val\n"
    "  =>\n"
    "    recover val let x = (make()).f; x end\n"
    "  fun box prim_default[T: Boxed[this->Cell ref] trn](\n"
    "    make: {(): T^} val)\n"
    "  =>\n"
    "    let r_prim = recover (make()).f end\n"
    "  fun box prim_default_kept[\n"
    "    A: (Cell iso | Cell trn),\n"
    "    T: Boxed[this->A] trn](\n"
    "    make: {(): T^} val)\n"
    "  =>\n"
    "    let r_prim_kept = recover (make()).f end\n"
    "class Holder\n"
    "  fun box corr_this_in_ctx(\n"
    "    make: {(): Pair[this->Cell ref, this->Cell ref] iso^} val): Cell val\n"
    "  =>\n"
    "    recover val let x = (make()).p._1; let y = x; y end\n"
    "  fun box corr_this_alias_in_ctx(\n"
    "    make: {(): Pair[AliasTo[this->Cell ref], AliasTo[this->Cell ref]]\n"
    "      iso^} val): Cell val\n"
    "  =>\n"
    "    recover val let x = (make()).p._1; let y = x; y end\n"
    "  fun box corr_nested_this_ctx(\n"
    "    make: {(): Pair[Boxed[this->Cell ref] ref, this->Cell ref] trn^}\n"
    "      val)\n"
    "  =>\n"
    "    let r_nested_this = recover (make()).p._1.f end\n"
    "  fun box corr_nested_this_ctx_kept(\n"
    "    make: {(): Pair[Boxed[this->Cell iso] ref, this->Cell ref] trn^}\n"
    "      val)\n"
    "  =>\n"
    "    let r_nested_kept = recover (make()).p._1.f end\n"
    "  fun box enclosing_this_correlates_inside_object(\n"
    "    make: {(): Pair[this->Cell ref, this->Cell ref] iso^} val)\n"
    "  =>\n"
    "    object\n"
    "      fun box inner(): Cell val =>\n"
    "        recover val let x = (make()).p._1; let y = x; y end\n"
    "    end\n";

  TEST_COMPILE(ok);
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("r_prim")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("r_prim")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("r_prim_kept")));
  ASSERT_TRUE(type_contains_thistype(type_of("r_prim_kept")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("r_nested_this")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("r_nested_this")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("r_nested_kept")));
  ASSERT_TRUE(type_contains_thistype(type_of("r_nested_kept")));

  const char* bad_cases[] = {
    "class Boxed[X]\n"
    "  var f: X\n"
    "  new create(f': X) => f = consume f'\n"
    "primitive P\n"
    "  fun f[T: Boxed[A] #any, A: Boxed[A] #any](make: {(): T^} val) =>\n"
    "    iftype T <: (Boxed[A] iso | Boxed[A] box) then\n"
    "      iftype A <: (Boxed[A] iso | Boxed[A] box) then\n"
    "        let r: A val = recover val (make()).f end\n"
    "      end\n"
    "    end\n",
    "class Boxed[X]\n"
    "  var f: X\n"
    "  new create(f': X) => f = consume f'\n"
    "primitive P\n"
    "  fun f[T: Boxed[A] #any, A: Boxed[A] #any](make: {(): T^} val) =>\n"
    "    iftype T <: (Boxed[A] iso | Boxed[A] ref) then\n"
    "      iftype A <: (Boxed[A] iso | Boxed[A] ref) then\n"
    "        let r: A iso = recover iso (make()).f end\n"
    "      end\n"
    "    end\n",
    // Aliased (T^->T)! with (iso | box) can be non-ephemeral iso, so recover
    // val fails.
    "class Boxed[X]\n"
    "  var f: X\n"
    "  new create(f': X) => f = consume f'\n"
    "primitive P\n"
    "  fun f[T: Boxed[T] #any](make: {(): T^} val) =>\n"
    "    iftype T <: (Boxed[T] iso | Boxed[T] box) then\n"
    "      let r: T val = recover val let y = (make()).f; y end\n"
    "    end\n",
    // Non-sendable sibling Cell ref beside T (which can be ref) prevents
    // lifting both elements in one tuple under default recover.
    "class Cell\n"
    "class Pair[X, Y]\n"
    "  var p: (X, Y)\n"
    "  new create(p': (X, Y)) => p = consume p'\n"
    "primitive P\n"
    "  fun f[T: Pair[T, Cell ref] #any](make: {(): T^} val) =>\n"
    "    iftype T <: (Pair[T, Cell ref] iso | Pair[T, Cell ref] ref) then\n"
    "      let r: (T iso, Cell iso) = recover (make()).p end\n"
    "    end\n",
    // T->A! with A narrowed to Boxed iso has A! = tag; recover iso fails.
    "class Boxed[X]\n"
    "  var f: X\n"
    "  new create(f': X) => f = consume f'\n"
    "  fun box aliased(): this->X! => f\n"
    "primitive P\n"
    "  fun f[T: Boxed[A] #any, A: T](make: {(): T} val) =>\n"
    "    iftype T <: (Boxed[A] iso | Boxed[A] ref) then\n"
    "      iftype A <: Boxed[A] iso then\n"
    "        recover iso (make()).aliased() end\n"
    "      end\n"
    "    end\n",
    // T^->T! with T in (iso | ref) can be iso^->iso! = tag; recover iso fails.
    "class Boxed[X]\n"
    "  var f: X\n"
    "  new create(f': X) => f = consume f'\n"
    "  fun box aliased(): this->X! => f\n"
    "primitive P\n"
    "  fun f[T: Boxed[T] #any](make: {(): T^} val) =>\n"
    "    iftype T <: (Boxed[T] iso | Boxed[T] ref) then\n"
    "      recover iso (make()).aliased() end\n"
    "    end\n",
    // T->A^ with A narrowed to Boxed val has A^ = val (not empty); recover
    // iso must fail.
    "class Boxed[X]\n"
    "  var f: X\n"
    "  new create(f': X) => f = consume f'\n"
    "  fun box eph(): this->X^ ? => error\n"
    "primitive P\n"
    "  fun f[T: Boxed[A] #any, A: T](make: {(): T} val) ? =>\n"
    "    iftype T <: (Boxed[A] val | Boxed[A] ref) then\n"
    "      iftype A <: Boxed[A] val then\n"
    "        recover iso (make()).eph()? end\n"
    "      end\n"
    "    end\n",
    // Enclosing `this` and an object literal's own `this` vary independently.
    "class Cell\n"
    "class Pair[X, Y]\n"
    "  var p: (X, Y)\n"
    "  new create(p': (X, Y)) => p = consume p'\n"
    "interface val Maker[X]\n"
    "  fun box apply[Y](): Pair[X, Y] iso^\n"
    "class Holder\n"
    "  fun box f(mk: Maker[this->Cell ref]) =>\n"
    "    object\n"
    "      fun box inner(): Cell val =>\n"
    "        recover val let x = mk[this->Cell ref]().p._1; let y = x; y end\n"
    "    end\n",
  };

  for(const char* src : bad_cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "can't recover to this capability");
  }
}

TEST_F(RecoverTest, Recover_ZeroInstantiationsViewpoint)
{
  const char* ok =
    "trait I1\n"
    "trait I2\n"
    "class Cell\n"
    "class Boxed\n"
    "class Other\n"
    "class Wrap[X]\n"
    "primitive P\n"
    "  fun dead_single[T: Boxed #read](s: {(): T->Cell ref} val) =>\n"
    "    iftype T <: Boxed iso then\n"
    "      let r1: Cell iso = recover iso s() end\n"
    "      let r2: (T->Cell ref, Cell iso) = recover (s(), Cell) end\n"
    "      let r3: (Cell iso, Cell iso) = recover iso (s(), Cell) end\n"
    "    end\n"
    "  fun dead_isect[T: Boxed #read](\n"
    "    s: {(): (T->I1 ref & T->I2 ref)} val)\n"
    "  =>\n"
    "    iftype T <: Boxed iso then\n"
    "      let r: (I1 iso & I2 iso) = recover iso s() end\n"
    "    end\n"
    "  // Unsatisfiable declared constraints give zero instantiations without\n"
    "  // an enclosing iftype.\n"
    "  fun declared_unsat_direct[U: (Boxed #read & Other #read)](\n"
    "    s: {(): U->Cell ref} val)\n"
    "  =>\n"
    "    let r: Cell iso = recover iso s() end\n"
    "  fun declared_unsat_typearg[T: Boxed #read,\n"
    "    U: (Boxed #read & Other #read)](s: {(): T->Wrap[U] ref} val)\n"
    "  =>\n"
    "    let r: Wrap[U] iso = recover iso s() end\n"
    "  // Nested iftypes on linked T and A are mutually unsatisfiable.\n"
    "  fun empty_joint_split[T: Boxed #read, A: T](\n"
    "    s: {(): T->A} val)\n"
    "  =>\n"
    "    iftype T <: Boxed val then\n"
    "      iftype A <: Boxed ref then\n"
    "        let r: A iso = recover iso s() end\n"
    "      end\n"
    "    end\n";

  TEST_COMPILE(ok);

  // An unrelated unsatisfiable iftype on U does not make T->Cell ref vacuous.
  const char* disconnected_dead =
    "class Cell\n"
    "class Boxed\n"
    "primitive P\n"
    "  fun f[T: Boxed #read, U: Boxed #read](s: {(): T->Cell ref} val) =>\n"
    "    iftype U <: Boxed iso then\n"
    "      let r: Cell iso^ = recover iso s() end\n"
    "    end\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(disconnected_dead, "can't recover to this capability");

  // Even in a dead branch, an unconstrained type parameter B that allows bare
  // types cannot be given capability iso.
  const char* dead_bare_typeparam =
    "class Boxed\n"
    "primitive P\n"
    "  fun f[T: Boxed #read, B](s: {(): T->B} val) =>\n"
    "    iftype T <: Boxed iso then\n"
    "      recover iso s() end\n"
    "    end\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(dead_bare_typeparam,
    "because its constraint allows bare types");

  // Even in a dead branch, a bare lambda nominal cannot recover to iso.
  const char* dead_bare_nominal =
    "class Boxed\n"
    "primitive P\n"
    "  fun f[T: Boxed #read](s: {(): T->@{()}} val) =>\n"
    "    iftype T <: Boxed iso then\n"
    "      recover iso s() end\n"
    "    end\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(dead_bare_nominal, "can't recover to this capability");
}

TEST_F(RecoverTest, Recover_UnchangedRecursiveTypeAliasPreserved)
{
  const char* src =
    "class Cell\n"
    "class Boxed\n"
    "type RecKeep is (None | Array[RecKeep] val)\n"
    "type RecRef is (None | Array[RecRef] ref)\n"
    "type RecIso is (Cell iso | Array[RecIso] iso)\n"
    "primitive P\n"
    "  fun keep_direct(x: RecKeep) =>\n"
    "    let r_direct = recover val x end\n"
    "  fun keep_box_view(s: {(): box->RecKeep} val) =>\n"
    "    let r_box_view = recover val s() end\n"
    "  fun keep_aliased_rec_iso(x: RecIso!) =>\n"
    "    let r_rec_iso = recover x end\n"
    "  fun unfold_changed(s: {(): RecRef} val) =>\n"
    "    let r_changed = recover val s() end\n"
    "  fun array_of_viewpoint(s: {(): Array[box->RecRef] ref} val) =>\n"
    "    let r_arr: Array[box->RecRef] val = recover val s() end\n";

  TEST_COMPILE(src);
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(type_of("r_direct")));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(type_of("r_box_view")));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(type_of("r_rec_iso")));
  ASSERT_EQ(TK_UNIONTYPE, ast_id(type_of("r_changed")));
}

TEST_F(RecoverTest, Recover_ViewpointOverDagAliasInBoundedTime)
{
  for(const char* op : {"|", "&"})
  {
    std::string src =
      "trait T1\n"
      "trait T2\n"
      "class Boxed\n"
      "type A0 is (T1 ref " + std::string(op) + " T2 ref)\n";

    for(int i = 1; i <= 40; i++)
    {
      std::string prev = "A" + std::to_string(i - 1);
      src += "type A" + std::to_string(i) + " is (" + prev + " " + op + " " +
        prev + ")\n";
    }

    src +=
      "primitive P\n"
      "  fun f[T: Boxed #read](s: {(): T->A40} val) =>\n"
      "    let r = recover val s() end\n";

    SCOPED_TRACE(op);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  // 40-level intersection DAG wrapping viewpoints inside an outer
  // intersection so the alias is not flattened at top level before recovery.
  {
    std::string src =
      "trait T1\n"
      "trait T2\n"
      "trait T3\n"
      "class Boxed\n"
      "type B0[T: Boxed #read] is (T->T1 ref & T->T2 ref)\n";

    for(int i = 1; i <= 40; i++)
    {
      std::string prev = "B" + std::to_string(i - 1) + "[T]";
      src += "type B" + std::to_string(i) + "[T: Boxed #read] is (" +
        prev + " & " + prev + ")\n";
    }

    src +=
      "primitive P\n"
      "  fun f[T: Boxed #read](s: {(): (T->T3 ref & B40[T])} val) =>\n"
      "    let r = recover val s() end\n";

    SCOPED_TRACE("B40_isect_dag");
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  {
    std::string src =
      "trait T1\n"
      "trait T2\n"
      "class Boxed\n"
      "type C0[T: Boxed #read] is (T->T1 ref | T->T2 ref)\n";

    for(int i = 1; i <= 40; i++)
    {
      std::string prev = "C" + std::to_string(i - 1) + "[T]";
      src += "type C" + std::to_string(i) + "[T: Boxed #read] is (" +
        prev + " | " + prev + ")\n";
    }

    src +=
      "primitive P\n"
      "  fun f[T: Boxed #read](s: {(): C40[T]} val) =>\n"
      "    let r = recover val s() end\n";

    SCOPED_TRACE("C40_union_dag");
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(RecoverTest, CanAutoRecover_NormalizedIntersectionTarget)
{
  const char* src =
    "trait SuperI\n"
    "trait SubI is SuperI\n"
    "trait GenSuperI[X]\n"
    "trait GenSubI[X] is GenSuperI[X]\n"
    "trait T1\n"
    "trait T2\n"
    "trait SubPairI is (T1 & T2)\n"
    "type PairI is (T1 val & T2 val)\n"
    "interface I1\n"
    "  fun tag m(): U8\n"
    "class Foo is (SubI & SubPairI)\n"
    "  new ref create() => None\n"
    "  fun tag m(): U8 => 0\n"
    "class GenFoo[X] is GenSubI[X]\n"
    "  new ref create() => None\n"
    "class Key\n"
    "class Boxed\n"
    "type Id[X] is X\n"
    "type AliasGen[X: Boxed #read, Y] is X->GenFoo[Y] ref\n"
    "type AliasGenFoo[X] is GenFoo[X] val\n"
    "type CompactedGen[X: Key #read] is GenFoo[X->Key ref] val\n"
    "type SameGen[X: Key #read] is\n"
    "  (Id[GenFoo[X->Key ref] val] | GenFoo[X->Key ref] val)\n"
    "type AliasSub[X, Y: Boxed val] is\n"
    "  (GenSubI[X] val & Y->GenSuperI[X] ref)\n"
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "primitive P\n"
    "  fun sub_super(): (SubI val & SuperI val) => Foo\n"
    "  fun super_sub(): (SuperI val & SubI val) => Foo\n"
    "  fun sub_any(): (SubI val & Any val) => Foo\n"
    "  fun any_sub(): (Any val & SubI val) => Foo\n"
    "  fun nested_isect_alias(): (PairI & SubPairI val) => Foo\n"
    "  fun view_declared[T: Boxed val](): (T->I1 ref & Any val) => Foo\n"
    "  fun view_narrowed[T: Boxed #read](y: (T->SubI ref & T->SuperI ref)):\n"
    "    (T->SubI ref & T->SuperI ref)\n"
    "  =>\n"
    "    iftype T <: Boxed val then Foo else y end\n"
    "  fun nested_isect_in_union[T: Boxed #read](\n"
    "    y: ((T->SubI ref & T->SuperI ref) | SubI val)):\n"
    "    ((T->SubI ref & T->SuperI ref) | SubI val)\n"
    "  =>\n"
    "    iftype T <: Boxed val then Foo else y end\n"
    "  fun nested_union_in_isect(): ((I1 iso^ | I1 val) & Any val) => Foo\n"
    "  fun pointwise_eph(): (SubI iso^ & SuperI iso^) => Foo\n"
    "  fun view_nominal_union(): (val->I1 ref | I1 iso^) => Foo\n"
    "  fun view_nominal_isect(): (val->I1 ref & Any val) => Foo\n"
    "  fun box this_in_typeargs():\n"
    "    (GenSubI[this->Boxed ref] val & GenSuperI[this->Boxed ref] val)\n"
    "  =>\n"
    "    GenFoo[this->Boxed ref]\n"
    "  fun val_view_unsat_typearg[U: (Key #read & Boxed #read)]():\n"
    "    val->GenFoo[U] ref\n"
    "  =>\n"
    "    GenFoo[U]\n"
    "  fun sat_view_unsat_typearg[T: Boxed val,\n"
    "    U: (Key #read & Boxed #read)](): T->GenFoo[U] ref\n"
    "  =>\n"
    "    GenFoo[U]\n"
    "  fun sat_view_union_unsat_typearg[T: Boxed #read,\n"
    "    U: (Key #read & Boxed #read)](\n"
    "    y: T->(GenFoo[U] ref | GenFoo[U] val)):\n"
    "    T->(GenFoo[U] ref | GenFoo[U] val)\n"
    "  =>\n"
    "    iftype T <: Boxed val then GenFoo[U] else y end\n"
    "  fun alias_gen_unsat_typearg[T: Boxed val,\n"
    "    U: (Key #read & Boxed #read)](): AliasGen[T, U]\n"
    "  =>\n"
    "    GenFoo[U]\n"
    "  fun alias_arrow_and_sub[T: Boxed val, U: (Key val & Boxed val)]():\n"
    "    AliasSub[U, T]\n"
    "  =>\n"
    "    GenFoo[U]\n"
    "  fun view_in_nominal_typearg[U: (Key #read & Boxed #read)]():\n"
    "    GenFoo[U->Key ref] val\n"
    "  =>\n"
    "    GenFoo[U->Key ref]\n"
    "  fun sat_outer_view_in_typearg[T: Boxed val,\n"
    "    U: (Key #read & Boxed #read)](): T->GenFoo[U->Key ref] ref\n"
    "  =>\n"
    "    GenFoo[U->Key ref]\n"
    "  fun eph_union_view_in_typearg[U: (Key #read & Boxed #read)]():\n"
    "    (GenFoo[U->Key ref] iso^ | GenFoo[U->Key ref] val)\n"
    "  =>\n"
    "    GenFoo[U->Key ref]\n"
    "  fun undec_view_in_typearg[A: (Impl #read & GrowTwo[U8] #read),\n"
    "    B: (A & Impl #read)](): GenFoo[B->Impl ref] val\n"
    "  =>\n"
    "    GenFoo[B->Impl ref]\n"
    "  fun sat_arrow_alias_genfoo[T: Boxed val,\n"
    "    U: (Key #read & Boxed #read)](): T->AliasGenFoo[U]\n"
    "  =>\n"
    "    GenFoo[U]\n"
    "  fun same_gen_alias[U: (Key #read & Boxed #read)](): SameGen[U] =>\n"
    "    GenFoo[U->Key ref]\n"
    "  fun compacted_gen_alias[U: (Key val & Boxed val)]():\n"
    "    CompactedGen[U]\n"
    "  =>\n"
    "    GenFoo[U->Key ref]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.sub_super()\n"
    "    P.super_sub()\n"
    "    P.sub_any()\n"
    "    P.any_sub()\n"
    "    P.nested_isect_alias()\n"
    "    P.view_declared[Boxed val]()\n"
    "    P.view_narrowed[Boxed val](recover Foo end)\n"
    "    P.nested_isect_in_union[Boxed val](recover Foo end)\n"
    "    P.nested_union_in_isect()\n"
    "    P.pointwise_eph()\n"
    "    P.view_nominal_union()\n"
    "    P.view_nominal_isect()\n"
    "    P.this_in_typeargs()\n";

  TEST_COMPILE_IR(src);
}

TEST_F(RecoverTest, CantAutoRecover_NonCollapsingOrInvalidIntersectionTarget)
{
  const struct
  {
    const char* src;
    const char* err;
    const char* err2;
  } cases[] = {
    {"trait T1\n"
      "trait T2\n"
      "class Foo is (T1 & T2)\n"
      "  new ref create() => None\n"
      "primitive P\n"
      "  fun f(): (T1 val & T2 val) => Foo\n",
      "function body isn't the result type",
      nullptr},
    {"interface I1\n"
      "  fun tag m(): U8\n"
      "interface I2\n"
      "  fun tag m(): U8\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "  fun tag m(): U8 => 0\n"
      "primitive P\n"
      "  fun f(): (I1 val & I2 val) => Foo\n",
      "function body isn't the result type",
      nullptr},
    // The compiler rejects a non-collapsing intersection with `this->` inside
    // a primitive fun box under an unsatisfiable iftype without crashing.
    {"trait T1[X]\n"
      "trait T2[X]\n"
      "class B\n"
      "class Foo[X] is (T1[X] & T2[X])\n"
      "  new ref create() => None\n"
      "primitive P\n"
      "  fun box f[A: B #read](\n"
      "    y: (T1[this->B ref] val & T2[this->B ref] val)):\n"
      "    (T1[this->B ref] val & T2[this->B ref] val)\n"
      "  =>\n"
      "    iftype A <: B iso then Foo[this->B ref] else y end\n",
      "function body isn't the result type",
      nullptr},
    // `this` can be a ref, so `T^->(this->SubI ref)` is an iso^ or a val, and
    // isn't always a `SubI val`.
    {"trait SuperI\n"
      "trait SubI is SuperI\n"
      "class Boxed\n"
      "class Foo is SubI\n"
      "  new ref create() => None\n"
      "primitive P\n"
      "  fun box f[T: Boxed iso](): (T^->(this->SubI ref) & SuperI val) =>\n"
      "    Foo\n",
      "can't be members of the same intersection type",
      "function body isn't the result type"},
    // The same alias outside and inside an intersection.
    {"trait SuperI\n"
      "trait SubI is SuperI\n"
      "class Boxed\n"
      "class Foo is SubI\n"
      "  new ref create() => None\n"
      "type Id[X: Any #any*] is X\n"
      "primitive P\n"
      "  fun box f[T: Boxed iso]():\n"
      "    (Id[T^->(this->SubI ref)] |\n"
      "      (Id[T^->(this->SubI ref)] & SuperI val))\n"
      "  =>\n"
      "    Foo\n",
      "can't be members of the same intersection type",
      "function body isn't the result type"},
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();

    if(c.err2 != nullptr)
    {
      TEST_ERRORS_2(c.src, c.err, c.err2);
    } else {
      TEST_ERRORS_1(c.src, c.err);
    }
  }

  // Earlier checks reject mismatched-ephemerality intersections; test via API.
  {
    const char* src =
      "interface I1\n"
      "  fun tag m(): U8\n"
      "type Pair[X, Y] is (X, Y)\n"
      "primitive P\n"
      "  fun f(i1_iso_eph: I1 iso^, any_val: Any val,\n"
      "    pair_tpl: Pair[Any val, Any val])\n"
      "  =>\n"
      "    None\n";
    TearDown();
    SetUp();
    TEST_COMPILE(src);

    ast_t* i1_iso_eph = type_of("i1_iso_eph");
    ast_t* any_val = type_of("any_val");
    ast_t* pair_tpl = type_of("pair_tpl");
    ASSERT_NE((void*)NULL, i1_iso_eph);
    ASSERT_NE((void*)NULL, any_val);
    ASSERT_NE((void*)NULL, pair_tpl);

    ast_t* bad_isect = ast_from(i1_iso_eph, TK_ISECTTYPE);
    ast_append(bad_isect, ast_dup(i1_iso_eph));
    ast_append(bad_isect, ast_dup(any_val));

    ast_t* res_isect = newref_target_type(bad_isect, NULL, &opt);
    EXPECT_EQ((void*)NULL, res_isect);
    ast_free_unattached(res_isect);

    ast_t* union_with_bad = ast_from(i1_iso_eph, TK_UNIONTYPE);
    ast_append(union_with_bad, ast_dup(bad_isect));
    ast_append(union_with_bad, ast_dup(any_val));

    ast_t* res_union = newref_target_type(union_with_bad, NULL, &opt);
    EXPECT_EQ((void*)NULL, res_union);
    ast_free_unattached(res_union);
    ast_free_unattached(union_with_bad);

    ast_t* alias_pair = ast_dup(pair_tpl);
    ast_t* pair_first = ast_child(ast_childidx(alias_pair, 1));
    ast_replace(&pair_first, ast_dup(bad_isect));
    ast_t* union_with_alias_tup = ast_from(i1_iso_eph, TK_UNIONTYPE);
    ast_append(union_with_alias_tup, alias_pair);
    ast_append(union_with_alias_tup, ast_dup(any_val));

    ast_t* res_alias_tup = newref_target_type(union_with_alias_tup, NULL,
      &opt);
    EXPECT_EQ((void*)NULL, res_alias_tup);
    ast_free_unattached(res_alias_tup);
    ast_free_unattached(union_with_alias_tup);

    ast_t* tup_with_bad = ast_from(i1_iso_eph, TK_TUPLETYPE);
    ast_append(tup_with_bad, bad_isect);
    ast_append(tup_with_bad, ast_dup(any_val));
    ast_t* union_with_tup = ast_from(i1_iso_eph, TK_UNIONTYPE);
    ast_append(union_with_tup, tup_with_bad);
    ast_append(union_with_tup, ast_dup(any_val));

    ast_t* res_tup_union = newref_target_type(union_with_tup, NULL, &opt);
    EXPECT_EQ((void*)NULL, res_tup_union);
    ast_free_unattached(res_tup_union);
    ast_free_unattached(union_with_tup);
  }
}

TEST_F(RecoverTest, CanAutoRecover_NarrowedUnionAndCompoundArrowTarget)
{
  const char* src =
    "trait Super\n"
    "class Sub is Super\n"
    "  new ref create() => None\n"
    "trait SuperI\n"
    "trait SubI is SuperI\n"
    "class Foo is SubI\n"
    "  new ref create() => None\n"
    "class Boxed\n"
    "type Id[X] is X\n"
    "type AliasUnion is (Foo ref | Foo val)\n"
    "type AliasIsect is (SubI ref & SuperI ref)\n"
    "type AliasFoo is Foo ref\n"
    "class Holder\n"
    "  fun box this_union(): (this->Foo val | Foo val) => Foo\n"
    "primitive P\n"
    "  fun narrowed_union_ret[T: Boxed #read](y: (T->Foo ref | Foo val)):\n"
    "    (T->Foo ref | Foo val)\n"
    "  =>\n"
    "    iftype T <: Boxed val then Foo else y end\n"
    "  fun narrowed_union_var[T: Boxed #read](y: (T->Foo ref | Foo val)) =>\n"
    "    var x: (T->Foo ref | Foo val) =\n"
    "      iftype T <: Boxed val then Foo else y end\n"
    "  fun arrow_union_decl[T: Boxed val](): T->(Foo ref | Foo val) => Foo\n"
    "  fun arrow_union_narrow[T: Boxed #read](y: T->(Foo ref | Foo val)):\n"
    "    T->(Foo ref | Foo val)\n"
    "  =>\n"
    "    iftype T <: Boxed val then Foo else y end\n"
    "  fun arrow_alias_union[T: Boxed #read](y: T->AliasUnion):\n"
    "    T->AliasUnion\n"
    "  =>\n"
    "    iftype T <: Boxed val then Foo else y end\n"
    "  fun arrow_isect_decl[T: Boxed val](): T->(SubI ref & SuperI ref) =>\n"
    "    Foo\n"
    "  fun arrow_isect_narrow[T: Boxed #read](y: T->(SubI ref & SuperI ref)):\n"
    "    T->(SubI ref & SuperI ref)\n"
    "  =>\n"
    "    iftype T <: Boxed val then Foo else y end\n"
    "  fun arrow_alias_isect[T: Boxed #read](y: T->AliasIsect):\n"
    "    T->AliasIsect\n"
    "  =>\n"
    "    iftype T <: Boxed val then Foo else y end\n"
    "  fun id_arrow_alias_isect[T: Boxed #read](y: Id[T]->AliasIsect):\n"
    "    Id[T]->AliasIsect\n"
    "  =>\n"
    "    iftype T <: Boxed val then Foo else y end\n"
    "  fun arrow_alias_foo[T: Boxed #read](y: T->AliasFoo): T->AliasFoo =>\n"
    "    iftype T <: Boxed val then Foo else y end\n"
    "  fun arrow_sub_super[T: Boxed val](): T->(Sub ref | Super val) => Sub\n"
    "  fun nested_arrow_union[T: Boxed val, U: Boxed #read](\n"
    "    y: T->(U->(Foo ref | Foo val))): T->(U->(Foo ref | Foo val))\n"
    "  =>\n"
    "    iftype U <: Boxed val then Foo else y end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h = Holder\n"
    "    h.this_union()\n"
    "    P.narrowed_union_ret[Boxed val](recover Foo end)\n"
    "    P.narrowed_union_var[Boxed val](recover Foo end)\n"
    "    P.arrow_union_decl[Boxed val]()\n"
    "    P.arrow_union_narrow[Boxed val](recover Foo end)\n"
    "    P.arrow_alias_union[Boxed val](recover Foo end)\n"
    "    P.arrow_isect_decl[Boxed val]()\n"
    "    P.arrow_isect_narrow[Boxed val](recover Foo end)\n"
    "    P.arrow_alias_isect[Boxed val](recover Foo end)\n"
    "    P.id_arrow_alias_isect[Boxed val](recover Foo end)\n"
    "    P.arrow_alias_foo[Boxed val](recover Foo end)\n"
    "    P.arrow_sub_super[Boxed val]()\n"
    "    P.nested_arrow_union[Boxed val, Boxed val](recover Foo end)\n";

  TEST_COMPILE_IR(src);

  // Construct unreduced TK_ARROW nodes directly to bypass flatten reduction.
  {
    const char* api_src =
      "trait SuperI\n"
      "trait SubI is SuperI\n"
      "class Foo is SubI\n"
      "  new ref create() => None\n"
      "class Boxed\n"
      "type Id[X] is X\n"
      "type AliasUnion is (Foo ref | Foo val)\n"
      "type AliasIsect is (SubI ref & SuperI ref)\n"
      "primitive P\n"
      "  fun f[T: Boxed #read](u: (Foo ref | Foo val), a: AliasUnion,\n"
      "    i: (SubI ref & SuperI ref), ai: AliasIsect)\n"
      "  =>\n"
      "    iftype T <: Boxed val then\n"
      "      let tp: T = recover Boxed end\n"
      "      let id_tp: Id[T] = recover Boxed end\n"
      "      None\n"
      "    end\n";
    TearDown();
    SetUp();
    TEST_COMPILE(api_src);

    ast_t* tp = type_of("tp");
    ast_t* id_tp = type_of("id_tp");
    ast_t* u_type = type_of("u");
    ast_t* a_type = type_of("a");
    ast_t* i_type = type_of("i");
    ast_t* ai_type = type_of("ai");
    ASSERT_NE((void*)NULL, tp);
    ASSERT_NE((void*)NULL, id_tp);
    ASSERT_NE((void*)NULL, u_type);
    ASSERT_NE((void*)NULL, a_type);
    ASSERT_NE((void*)NULL, i_type);
    ASSERT_NE((void*)NULL, ai_type);

    ast_t* union_arrow = ast_from(tp, TK_ARROW);
    ast_append(union_arrow, ast_dup(tp));
    ast_append(union_arrow, ast_dup(u_type));
    ast_t* res1 = newref_target_type(union_arrow, NULL, &opt);
    ASSERT_NE((void*)NULL, res1);
    ASSERT_EQ(TK_NOMINAL, ast_id(res1));
    EXPECT_EQ(TK_VAL, type_cap(res1));
    ast_free_unattached(res1);
    ast_free_unattached(union_arrow);

    ast_t* spine_arrow = ast_from(id_tp, TK_ARROW);
    ast_append(spine_arrow, ast_dup(id_tp));
    ast_append(spine_arrow, ast_dup(a_type));
    ast_t* res2 = newref_target_type(spine_arrow, NULL, &opt);
    ASSERT_NE((void*)NULL, res2);
    ASSERT_EQ(TK_NOMINAL, ast_id(res2));
    EXPECT_EQ(TK_VAL, type_cap(res2));
    ast_free_unattached(res2);
    ast_free_unattached(spine_arrow);

    ast_t* isect_arrow = ast_from(tp, TK_ARROW);
    ast_append(isect_arrow, ast_dup(tp));
    ast_append(isect_arrow, ast_dup(i_type));
    ast_t* res3 = newref_target_type(isect_arrow, NULL, &opt);
    ASSERT_NE((void*)NULL, res3);
    ASSERT_EQ(TK_NOMINAL, ast_id(res3));
    EXPECT_STREQ("SubI", ast_name(ast_childidx(res3, 1)));
    EXPECT_EQ(TK_VAL, type_cap(res3));
    ast_free_unattached(res3);
    ast_free_unattached(isect_arrow);

    ast_t* spine_isect = ast_from(id_tp, TK_ARROW);
    ast_append(spine_isect, ast_dup(id_tp));
    ast_append(spine_isect, ast_dup(ai_type));
    ast_t* res4 = newref_target_type(spine_isect, NULL, &opt);
    ASSERT_NE((void*)NULL, res4);
    ASSERT_EQ(TK_NOMINAL, ast_id(res4));
    EXPECT_STREQ("SubI", ast_name(ast_childidx(res4, 1)));
    EXPECT_EQ(TK_VAL, type_cap(res4));
    ast_free_unattached(res4);
    ast_free_unattached(spine_isect);
  }
}

TEST_F(RecoverTest, CantAutoRecover_NonCollapsingUnionOrNonUniformOriginTarget)
{
  const char* cases[] = {
    "class Foo\n"
    "  new ref create() => None\n"
    "class Bar\n"
    "class Boxed\n"
    "primitive P\n"
    "  fun f[T: Boxed #read](y: (T->Foo ref | Bar val)):\n"
    "    (T->Foo ref | Bar val)\n"
    "  =>\n"
    "    iftype T <: Boxed val then Foo else y end\n",
    "class Foo\n"
    "  new ref create() => None\n"
    "class Bar\n"
    "class Boxed\n"
    "primitive P\n"
    "  fun f[T: Boxed #read](y: T->(Foo ref | Bar val)):\n"
    "    T->(Foo ref | Bar val)\n"
    "  =>\n"
    "    iftype T <: Boxed val then Foo else y end\n",
    "trait T1\n"
    "trait T2\n"
    "class Foo is (T1 & T2)\n"
    "  new ref create() => None\n"
    "class Boxed\n"
    "primitive P\n"
    "  fun f[T: Boxed #read](y: T->(T1 ref & T2 ref)):\n"
    "    T->(T1 ref & T2 ref)\n"
    "  =>\n"
    "    iftype T <: Boxed val then Foo else y end\n",
    "interface I1\n"
    "  fun tag m(): U8\n"
    "interface I2\n"
    "  fun tag m(): U8\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "  fun tag m(): U8 => 0\n"
    "class Boxed\n"
    "primitive P\n"
    "  fun f[T: Boxed #read](y: T->(I1 ref & I2 ref)):\n"
    "    T->(I1 ref & I2 ref)\n"
    "  =>\n"
    "    iftype T <: Boxed val then Foo else y end\n",
    "class Foo\n"
    "  new ref create() => None\n"
    "class Boxed\n"
    "primitive P\n"
    "  fun f[T: Boxed ref, U: Boxed #read](): T->(U->Foo ref) => Foo\n",
    // Normalization stops on recursive alias cycles without vacuous folding.
    "class Box[X]\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Rec is (Foo val | Box[Rec] val)\n"
    "primitive P\n"
    "  fun f(): Rec => Foo\n"
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "function body isn't the result type");
  }
}

TEST_F(RecoverTest, CanAutoRecover_DeclaredSimplificationAndMixedTargets)
{
  const char* src =
    "trait SuperI\n"
    "trait SubI is SuperI\n"
    "interface I1\n"
    "  fun tag m(): U8\n"
    "interface I2\n"
    "  fun tag n(): U8\n"
    "class Key\n"
    "class Boxed\n"
    "class Bar\n"
    "class Foo is SubI\n"
    "  new ref create() => None\n"
    "  fun tag m(): U8 => 0\n"
    "  fun tag n(): U8 => 0\n"
    "interface GenSuper[X]\n"
    "  fun tag g(): U8\n"
    "interface GenI1[X]\n"
    "  fun tag m(): U8\n"
    "interface GenI2[X]\n"
    "  fun tag n(): U8\n"
    "class GenFoo[X]\n"
    "  new ref create() => None\n"
    "  fun tag g(): U8 => 0\n"
    "  fun tag m(): U8 => 0\n"
    "  fun tag n(): U8 => 0\n"
    "class GenBar[X]\n"
    "  new ref create() => None\n"
    "  fun tag g(): U8 => 0\n"
    "type Id[X] is X\n"
    "type Bang[X] is X!\n"
    "type AliasGenFoo[X] is GenFoo[X] val\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "type Mixed[X: Key #read, Y: Boxed #read] is (X->Foo ref | Y->Foo ref)\n"
    "type AliasUnion2[X: Key #read] is X->(Foo ref | Bar ref)\n"
    "type AliasIsect2[X: Key #read] is (X->I1 ref & X->I2 ref)\n"
    "type AliasGenUnion[X: Key #read, Y: Key #read] is\n"
    "  X->(GenFoo[Y] ref | GenBar[Y] ref)\n"
    "type AliasGenIsect[X: Key #read, Y: Key #read] is\n"
    "  (X->GenI1[Y] ref & X->GenI2[Y] ref)\n"
    "type AliasIgnore[X: Boxed #read, Unused] is X->Foo ref\n"
    "type ViewI1[X: Key #read] is X->I1 ref\n"
    "type ViewSubI[X: Key #read] is X->SubI ref\n"
    "type ViewSuperI[X: Boxed #read] is X->SuperI ref\n"
    "type ViewGenSub[X: Key #read] is X->GenFoo[X] val\n"
    "interface ContraI1[X]\n"
    "  fun tag take(x: X)\n"
    "  fun tag extra(): U8\n"
    "interface ContraI2[X]\n"
    "  fun tag take(x: X)\n"
    "class ContraFoo[X]\n"
    "  new ref create() => None\n"
    "  fun tag take(x: X) => None\n"
    "  fun tag extra(): U8 => 0\n"
    // True TK_ARROW under an unsatisfiable iftype: B: (A & (Key trn | Key
    // ref)) keeps B->Foo iso^ as a TK_ARROW after flatten and simplifies to
    // Foo iso^ under declared constraints.
    "class G1Arrow[A: Key #any, B: (A & (Key trn | Key ref))]\n"
    "  fun single(mk: {(): B->Foo iso^} val): B->Foo iso^ =>\n"
    "    iftype B <: Key ref then\n"
    "      iftype A <: Key val then Foo else mk() end\n"
    "    else\n"
    "      mk()\n"
    "    end\n"
    "  fun union_with_iso(mk: {(): (B->Foo iso^ | Foo iso)} val):\n"
    "    (B->Foo iso^ | Foo iso)\n"
    "  =>\n"
    "    iftype B <: Key ref then\n"
    "      iftype A <: Key val then Foo else mk() end\n"
    "    else\n"
    "      mk()\n"
    "    end\n"
    "class G1Alias[A: Key #any, B: (A & Key val)]\n"
    "  fun single(y: B->Foo ref): B->Foo ref =>\n"
    "    iftype A <: Key iso then Foo else y end\n"
    "  fun alias_view(y: AliasView[B]): AliasView[B] =>\n"
    "    iftype A <: Key iso then Foo else y end\n"
    "  fun alias_isect_any(y: (ViewI1[B] & Any val)):\n"
    "    (ViewI1[B] & Any val)\n"
    "  =>\n"
    "    iftype A <: Key iso then Foo else y end\n"
    "  fun alias_union_in_any(y: (AliasUnion2[B] | Any val)):\n"
    "    (AliasUnion2[B] | Any val)\n"
    "  =>\n"
    "    iftype A <: Key iso then Foo else y end\n"
    "  fun alias_isect_in_i1(y: (AliasIsect2[B] | I1 val)):\n"
    "    (AliasIsect2[B] | I1 val)\n"
    "  =>\n"
    "    iftype A <: Key iso then Foo else y end\n"
    "class GMixed[A: Key #any, B: (A & Key val), C: Boxed #read]\n"
    "  fun mixed_union(y: (AliasView[B] | C->Foo ref)):\n"
    "    (AliasView[B] | C->Foo ref)\n"
    "  =>\n"
    "    iftype A <: Key iso then\n"
    "      iftype C <: Boxed val then Foo else y end\n"
    "    else\n"
    "      y\n"
    "    end\n"
    "  fun mixed_isect() =>\n"
    "    iftype C <: Boxed val then\n"
    "      iftype A <: Key iso then\n"
    "        let r: (ViewSubI[B] & ViewSuperI[C]) = Foo\n"
    "      end\n"
    "    end\n"
    "  fun id_mixed_union(y: Id[(AliasView[B] | C->Foo ref)]):\n"
    "    Id[(AliasView[B] | C->Foo ref)]\n"
    "  =>\n"
    "    iftype A <: Key iso then\n"
    "      iftype C <: Boxed val then Foo else y end\n"
    "    else\n"
    "      y\n"
    "    end\n"
    "  fun id_mixed_isect() =>\n"
    "    iftype C <: Boxed val then\n"
    "      iftype A <: Key iso then\n"
    "        let r: Id[(ViewSubI[B] & ViewSuperI[C])] = Foo\n"
    "      end\n"
    "    end\n"
    "  fun mixed_alias(y: Mixed[B, C]): Mixed[B, C] =>\n"
    "    iftype A <: Key iso then\n"
    "      iftype C <: Boxed val then Foo else y end\n"
    "    else\n"
    "      y\n"
    "    end\n"
    "  fun bang_mixed_alias(y: Bang[Mixed[B, C]]): Bang[Mixed[B, C]] =>\n"
    "    iftype A <: Key iso then\n"
    "      iftype C <: Boxed val then Foo else y end\n"
    "    else\n"
    "      y\n"
    "    end\n"
    // Unused alias type arguments do not affect a live viewpoint when another
    // parameter or a sibling referencing it has an unsatisfiable guard.
    "class GUnused[T: Boxed #read, A: Key #any, B: (A & Key #read)]\n"
    "  fun f(y: AliasIgnore[T, B]): AliasIgnore[T, B] =>\n"
    "    iftype T <: Boxed val then\n"
    "      iftype B <: Key val then\n"
    "        iftype A <: Key iso then Foo else y end\n"
    "      else\n"
    "        y\n"
    "      end\n"
    "    else\n"
    "      y\n"
    "    end\n"
    "class GUnusedRev[T: Boxed #read, A: Key #read, B: (A & Key val)]\n"
    "  fun f(y: AliasIgnore[T, A]): AliasIgnore[T, A] =>\n"
    "    iftype T <: Boxed val then\n"
    "      iftype A <: Key val then\n"
    "        iftype B <: Key ref then Foo else y end\n"
    "      else\n"
    "        y\n"
    "      end\n"
    "    else\n"
    "      y\n"
    "    end\n"
    // Declared-constraint simplification of ViewGenSub[B] and ViewGenSub[B]!
    // preserves narrowed B in GenFoo's typeargs.
    "class GRestore[A: Key #any, B: (A & Key #read)]\n"
    "  fun view_union(y: (ViewGenSub[B] | GenFoo[B] iso^)):\n"
    "    (ViewGenSub[B] | GenFoo[B] iso^)\n"
    "  =>\n"
    "    iftype B <: Key val then\n"
    "      iftype A <: Key iso then GenFoo[B] else consume y end\n"
    "    else\n"
    "      consume y\n"
    "    end\n"
    "  fun view_bang_union(y: (ViewGenSub[B]! | GenFoo[B] iso^)):\n"
    "    (ViewGenSub[B]! | GenFoo[B] iso^)\n"
    "  =>\n"
    "    iftype B <: Key val then\n"
    "      iftype A <: Key iso then GenFoo[B] else consume y end\n"
    "    else\n"
    "      consume y\n"
    "    end\n"
    "  fun view_local_narrowed() =>\n"
    "    iftype B <: Key val then\n"
    "      iftype A <: Key iso then\n"
    "        let r1: (ViewGenSub[B] | GenFoo[B] iso^) = GenFoo[B]\n"
    "        let r2: (ViewGenSub[B]! | GenFoo[B] iso^) = GenFoo[B]\n"
    "      end\n"
    "    end\n"
    "class GRestoreCompound[A: Key #any, B: (A & Key val), C: Key #read]\n"
    "  fun gen_union(y: (AliasGenUnion[B, C] | GenSuper[C] val)):\n"
    "    (AliasGenUnion[B, C] | GenSuper[C] val)\n"
    "  =>\n"
    "    iftype C <: Key val then\n"
    "      iftype A <: Key iso then GenFoo[C] else y end\n"
    "    else\n"
    "      y\n"
    "    end\n"
    "  fun gen_isect(y: (AliasGenIsect[B, C] | GenI1[C] val)):\n"
    "    (AliasGenIsect[B, C] | GenI1[C] val)\n"
    "  =>\n"
    "    iftype C <: Key val then\n"
    "      iftype A <: Key iso then GenFoo[C] else y end\n"
    "    else\n"
    "      y\n"
    "    end\n"
    "class GObjPositive[A: Key #any, B: (A & Key #read)]\n"
    "  fun make() => None\n"
    "  fun make() iftype B <: Key val and A <: Key iso =>\n"
    "    object\n"
    "      fun f(): (ViewGenSub[B] | GenFoo[B] iso^) => GenFoo[B]\n"
    "    end\n"
    "class GObjLinked[A: Key val, B: A]\n"
    "  fun make() => None\n"
    "  fun make() iftype A <: Key ref and B <: Key iso =>\n"
    "    object\n"
    "      fun f(): B->(ContraI1[A] ref & ContraI2[B] ref) => ContraFoo[A]\n"
    "    end\n"
    "class GObjHalfLinked[A: Key val, B: A]\n"
    "  fun make() => None\n"
    "  fun make() iftype B <: Key iso =>\n"
    "    object\n"
    "      fun f(): B->(ContraI1[A] ref & ContraI2[B] ref) => ContraFoo[A]\n"
    "    end\n"
    "interface HasSelf[X]\n"
    "  fun tag self_m(): U8\n"
    "class SelfKey\n"
    "  fun tag self_m(): U8 => 0\n"
    "class GObjFBound[A: (SelfKey val & HasSelf[A] val)]\n"
    "  fun make() => None\n"
    "  fun make() iftype A <: SelfKey ref =>\n"
    "    object\n"
    "      fun f(): (ContraI1[HasSelf[A] val] val & ContraI2[A] val) =>\n"
    "        ContraFoo[HasSelf[A] val]\n"
    "    end\n"
    "class GObjUnnarrowedFBound[A: (SelfKey val & HasSelf[A] val),\n"
    "  B: Key #read]\n"
    "  fun make() => None\n"
    "  fun make() iftype B <: Key val =>\n"
    "    object\n"
    "      fun f(a: A): (ContraI1[HasSelf[A] val] val & ContraI2[A] val) =>\n"
    "        ContraFoo[HasSelf[A] val]\n"
    "    end\n"
    "class GObjUnrelatedSibling[A: Key #read, C: Key val]\n"
    "  fun make() => None\n"
    "  fun make() iftype A <: Key val and C <: Key ref =>\n"
    "    object\n"
    "      fun f(y: A->Foo ref, z: (C | None)): A->Foo ref => Foo\n"
    "    end\n"
    "type IgnoreSecond[X, Y] is X\n"
    "class GObjUnusedAliasSibling[A: Key #read,\n"
    "  C: IgnoreSecond[Key val, A]]\n"
    "  fun make() => None\n"
    "  fun make() iftype A <: Key val and C <: Key ref =>\n"
    "    object\n"
    "      fun f(y: A->Foo ref, z: (C | None)): A->Foo ref => Foo\n"
    "    end\n"
    "class GObjUnusedTransAlias[A: Key #read,\n"
    "  B: IgnoreSecond[Key val, A]]\n"
    "  fun make() => None\n"
    "  fun make() iftype A <: Key val =>\n"
    "    object\n"
    "      fun f(): B->Foo ref => Foo\n"
    "    end\n"
    "class RecBox[X]\n"
    "type Rec is (Foo val | RecBox[Rec] val)\n"
    "type RecView[X: Key #read] is (X->Foo ref | RecBox[RecView[X]] val)\n"
    "class GRec[A: Key #any, B: (A & Key val)]\n"
    "  fun rec_any(y: (Rec | Any val)): (Rec | Any val) => Foo\n"
    "  fun rec_view_any(y: (RecView[B] | Any val)): (RecView[B] | Any val) =>\n"
    "    iftype A <: Key iso then Foo else y end\n"
    "trait GenSuperI[X]\n"
    "trait GenSubI[X] is GenSuperI[X]\n"
    "class GenSubFoo[X] is GenSubI[X]\n"
    "  new ref create() => None\n"
    "type AliasTupUnion[X: Key #read] is (X->Foo ref | (U8, U8))\n"
    "type AliasPair[X: Key #read] is (X->Foo ref, U8)\n"
    "type AliasTP[X: Key #read, T: Foo val] is (X->Foo ref | T)\n"
    "class GExtra[A: Key #any, B: (A & Key val), C: (A & Key #read),\n"
    "  T: Foo val]\n"
    "  fun isect_generic(y: (GenSubI[C] val & GenSuperI[C] val)):\n"
    "    (GenSubI[C] val & GenSuperI[C] val)\n"
    "  =>\n"
    "    iftype C <: Key val then\n"
    "      iftype A <: Key iso then GenSubFoo[C] else y end\n"
    "    else\n"
    "      y\n"
    "    end\n"
    "  fun alias_tup_union(y: (AliasTupUnion[B] | Any val)):\n"
    "    (AliasTupUnion[B] | Any val)\n"
    "  =>\n"
    "    iftype A <: Key iso then Foo else y end\n"
    "  fun alias_pair_union(y: (AliasPair[B] | Any val)):\n"
    "    (AliasPair[B] | Any val)\n"
    "  =>\n"
    "    iftype A <: Key iso then Foo else y end\n"
    "  fun alias_tp_any(y: (AliasTP[B, T] | Any val)):\n"
    "    (AliasTP[B, T] | Any val)\n"
    "  =>\n"
    "    iftype A <: Key iso then Foo else y end\n"
    // Non-viewpoint aliases, unions, and intersections containing a
    // declared-unsatisfiable or undecided type parameter only in nominal
    // typeargs still recover cleanly.
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "type Undecided is (Impl val & GrowTwo[U8] val)\n"
    "primitive PNonViewAlias\n"
    "  fun direct[A: (Key iso | Boxed val), B: (A & Key val)]():\n"
    "    GenFoo[B] val\n"
    "  =>\n"
    "    GenFoo[B]\n"
    "  fun alias_direct[A: (Key iso | Boxed val), B: (A & Key val)]():\n"
    "    AliasGenFoo[B]\n"
    "  =>\n"
    "    GenFoo[B]\n"
    "  fun alias_id[A: (Key iso | Boxed val), B: (A & Key val)]():\n"
    "    Id[GenFoo[B] val]\n"
    "  =>\n"
    "    GenFoo[B]\n"
    "  fun union_unsat[A: (Key iso | Boxed val), B: (A & Key val)]():\n"
    "    (GenFoo[B] iso^ | GenFoo[B] val)\n"
    "  =>\n"
    "    GenFoo[B]\n"
    "  fun isect_unsat[A: (Key iso | Boxed val), B: (A & Key val)]():\n"
    "    (GenSubI[B] val & GenSuperI[B] val)\n"
    "  =>\n"
    "    GenSubFoo[B]\n"
    "  fun union_undec[A: Undecided, B: (A & Impl val)]():\n"
    "    (GenFoo[B] iso^ | GenFoo[B] val)\n"
    "  =>\n"
    "    GenFoo[B]\n"
    "  fun isect_undec[A: Undecided, B: (A & Impl val)]():\n"
    "    (GenSubI[B] val & GenSuperI[B] val)\n"
    "  =>\n"
    "    GenSubFoo[B]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let g1a = G1Arrow[Key ref, Key ref]\n"
    "    g1a.single({(): Foo iso^ => recover Foo end})\n"
    "    g1a.union_with_iso({(): Foo iso^ => recover Foo end})\n"
    "    let g1 = G1Alias[Key val, Key val]\n"
    "    g1.single(recover Foo end)\n"
    "    g1.alias_view(recover Foo end)\n"
    "    g1.alias_isect_any(recover Foo end)\n"
    "    g1.alias_union_in_any(recover Foo end)\n"
    "    g1.alias_isect_in_i1(recover Foo end)\n"
    "    let gm = GMixed[Key val, Key val, Boxed val]\n"
    "    gm.mixed_union(recover Foo end)\n"
    "    gm.mixed_isect()\n"
    "    gm.id_mixed_union(recover Foo end)\n"
    "    gm.id_mixed_isect()\n"
    "    gm.mixed_alias(recover Foo end)\n"
    "    gm.bang_mixed_alias(recover Foo end)\n"
    "    let gu = GUnused[Boxed val, Key val, Key val]\n"
    "    gu.f(recover Foo end)\n"
    "    let gur = GUnusedRev[Boxed val, Key val, Key val]\n"
    "    gur.f(recover Foo end)\n"
    "    let gr = GRestore[Key val, Key val]\n"
    "    gr.view_union(recover GenFoo[Key val] end)\n"
    "    gr.view_bang_union(recover GenFoo[Key val] end)\n"
    "    gr.view_local_narrowed()\n"
    "    let grc = GRestoreCompound[Key val, Key val, Key val]\n"
    "    grc.gen_union(recover GenFoo[Key val] end)\n"
    "    grc.gen_isect(recover GenFoo[Key val] end)\n"
    "    let gop = GObjPositive[Key val, Key val]\n"
    "    gop.make()\n"
    "    let gol = GObjLinked[Key val, Key val]\n"
    "    gol.make()\n"
    "    let gohl = GObjHalfLinked[Key val, Key val]\n"
    "    gohl.make()\n"
    "    let gofb = GObjFBound[SelfKey val]\n"
    "    gofb.make()\n"
    "    let gouf = GObjUnnarrowedFBound[SelfKey val, Key val]\n"
    "    gouf.make()\n"
    "    let gous = GObjUnrelatedSibling[Key val, Key val]\n"
    "    gous.make()\n"
    "    let gouas = GObjUnusedAliasSibling[Key val, Key val]\n"
    "    gouas.make()\n"
    "    let gouta = GObjUnusedTransAlias[Key val, Key val]\n"
    "    gouta.make()\n"
    "    let grec = GRec[Key val, Key val]\n"
    "    grec.rec_any(recover Foo end)\n"
    "    grec.rec_view_any(recover Foo end)\n"
    "    let ge = GExtra[Key val, Key val, Key val, Foo val]\n"
    "    ge.isect_generic(recover GenSubFoo[Key val] end)\n"
    "    ge.alias_tup_union(recover Foo end)\n"
    "    ge.alias_pair_union(recover Foo end)\n"
    "    ge.alias_tp_any(recover Foo end)\n";

  TEST_COMPILE_IR(src);

  {
    const char* restore_src =
      "class Key\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "class GenFoo[X: Any #any*]\n"
      "  new ref create() => None\n"
      "class Gen9[X1, X2, X3, X4, X5, X6, X7, X8, X9]\n"
      "  new ref create() => None\n"
      "class GenPair[X, Y]\n"
      "  new ref create() => None\n"
      "type Bang[X: Any #any*] is X!\n"
      "type ViewGenSub[X: Key #read] is X->GenFoo[X] val\n"
      "type ViewGenBox[X: Key #read] is X->GenFoo[X box] val\n"
      "type ViewGenStar[X: Key #read, Y: Key #any*] is X->GenFoo[Y!] val\n"
      "type ViewGenBang2[X: Key #read, Y: Key #any*] is\n"
      "  X->GenFoo[Bang[Y!]] val\n"
      "type ViewGen9[X1: Key #read, X2, X3, X4, X5, X6, X7, X8, X9] is\n"
      "  X1->Gen9[X1, X2, X3, X4, X5, X6, X7, X8, X9] val\n"
      "class GArrowApi[A: Key #any, B: (A & (Key trn | Key ref))]\n"
      "  fun f(mk: {(): B->Foo iso^} val) =>\n"
      "    iftype B <: Key ref then\n"
      "      iftype A <: Key val then\n"
      "        object\n"
      "          fun target(): B->Foo iso^ => mk()\n"
      "        end\n"
      "      end\n"
      "    end\n"
      "class GObjRestore[A: Key #any, B: (A & Key #read)]\n"
      "  fun make() => None\n"
      "  fun make() iftype B <: Key val =>\n"
      "    object\n"
      "      fun f(obj_view: ViewGenSub[B], obj_b: B) =>\n"
      "        iftype A <: Key iso then\n"
      "          let inner_view: ViewGenSub[B] = obj_view\n"
      "          let inner_obj_b: B = obj_b\n"
      "          None\n"
      "        end\n"
      "        iftype B <: Key ref then\n"
      "          let inner_b: B = obj_b\n"
      "          None\n"
      "        end\n"
      "    end\n"
      "class GObjStarCaps[A: Key #any*]\n"
      "  fun make() => None\n"
      "  fun make() iftype A <: Key val =>\n"
      "    object\n"
      "      fun f(a: A, w: A val) =>\n"
      "        let obj_star_a: A = a\n"
      "        let obj_written_val: A val = w\n"
      "        None\n"
      "    end\n"
      "class GObjInnerStar[A: Key #any*]\n"
      "  fun make() => None\n"
      "  fun make() iftype A <: Key #any =>\n"
      "    object\n"
      "      fun f(a: A) =>\n"
      "        iftype A <: Key iso then\n"
      "          let obj_inner_iso_bang: A! = a\n"
      "          None\n"
      "        end\n"
      "    end\n"
      "class GObjInnerSend[A: Key #send*]\n"
      "  fun make() => None\n"
      "  fun make() iftype A <: Key val =>\n"
      "    object\n"
      "      fun f(a: A) =>\n"
      "        iftype A <: Key #send* then\n"
      "          let oib_plain: A = a\n"
      "          None\n"
      "        end\n"
      "    end\n"
      "class GObjInnerSendBang[A: Key #any*]\n"
      "  fun make() => None\n"
      "  fun make() iftype A <: Key #send* =>\n"
      "    object\n"
      "      fun f(a: A) =>\n"
      "        iftype A <: Key #send* then\n"
      "          let oib_bang2: Bang[A!] = a\n"
      "          None\n"
      "        end\n"
      "    end\n"
      "class GObjUnusedTransAlias[A: Key #read]\n"
      "  fun make() => None\n"
      "  fun make() iftype A <: Key val =>\n"
      "    object\n"
      "      fun f[B: IgnoreSecond[Key val, A],\n"
      "        C: IgnoreSecond[A, Key val]](b: B, c: C)\n"
      "      =>\n"
      "        let unused_trans_b: B = b\n"
      "        let used_trans_c: C = c\n"
      "        None\n"
      "    end\n"
      "class G9[A: Key #any,\n"
      "  B1: (A & Key #read), B2: (A & Key #read), B3: (A & Key #read),\n"
      "  B4: (A & Key #read), B5: (A & Key #read), B6: (A & Key #read),\n"
      "  B7: (A & Key #read), B8: (A & Key #read), B9: (A & Key #read)]\n"
      "  fun f(v9: ViewGen9[B1, B2, B3, B4, B5, B6, B7, B8, B9]) =>\n"
      "    iftype B1 <: Key val then\n"
      "      iftype B2 <: Key val then\n"
      "        iftype B3 <: Key val then\n"
      "          iftype B4 <: Key val then\n"
      "            iftype B5 <: Key val then\n"
      "              iftype B6 <: Key val then\n"
      "                iftype B7 <: Key val then\n"
      "                  iftype B8 <: Key val then\n"
      "                    iftype B9 <: Key val then\n"
      "                      iftype A <: Key iso then\n"
      "                        let heap_target:\n"
      "                          ViewGen9[B1, B2, B3, B4, B5, B6, B7, B8, B9]\n"
      "                          = v9\n"
      "                        None\n"
      "                      end\n"
      "                    end\n"
      "                  end\n"
      "                end\n"
      "              end\n"
      "            end\n"
      "          end\n"
      "        end\n"
      "      end\n"
      "    end\n"
      "type IgnoreSecond[X, Y] is X\n"
      "trait GenSuperI[X]\n"
      "trait GenSubI[X] is GenSuperI[X]\n"
      "class G[A: Key #any, B: (A & Key #read), C: Key #any*]\n"
      "  fun g(p0: C, a0: C^, b0: Bang[C^]) => None\n"
      "  fun g(star_send_plain: C, star_send_eph: C^,\n"
      "    star_send_eph_bang: Bang[C^])\n"
      "    iftype C <: Key #send*\n"
      "  =>\n"
      "    None\n"
      "  fun f(v1: ViewGenSub[B], v2: ViewGenBox[B],\n"
      "    v4: ViewGenStar[B, C], v5: ViewGenBang2[B, C], c: C!,\n"
      "    c2: Bang[C!], b_val: B val,\n"
      "    b_root: B, gi: (GenSubI[B] val & GenSuperI[B] val))\n"
      "  =>\n"
      "    iftype B <: Key val then\n"
      "      let explicit_val: B val = b_val\n"
      "      let narrowed_b: B = b_val\n"
      "      iftype A <: Key iso then\n"
      "        let restored_target: ViewGenSub[B] = v1\n"
      "        let written_box: ViewGenBox[B] = v2\n"
      "        let isect_gen_target: (GenSubI[B] val & GenSuperI[B] val) = gi\n"
      "        iftype C <: Key iso then\n"
      "          let star_to_iso: ViewGenStar[B, C] = v4\n"
      "          None\n"
      "        end\n"
      "        iftype C <: Key val then\n"
      "          let star_to_val: ViewGenStar[B, C] = v4\n"
      "          None\n"
      "        end\n"
      "        iftype C <: Key #send* then\n"
      "          let star_send_bang: C! = consume c\n"
      "          let star_send_bang2: Bang[C!] = c2\n"
      "          let star_bang2_view: ViewGenBang2[B, C] = v5\n"
      "          None\n"
      "        end\n"
      "      end\n"
      "    end\n"
      "    let unused_pair: IgnoreSecond[Foo val, B] = Foo\n";
    TearDown();
    SetUp();
    TEST_COMPILE(restore_src);

    ast_t* arrow_target = NULL;
    std::vector<ast_t*> stack = {module};
    while(!stack.empty() && (arrow_target == NULL))
    {
      ast_t* cur = stack.back();
      stack.pop_back();
      if((ast_id(cur) == TK_FUN) &&
        (strcmp(ast_name(ast_childidx(cur, 1)), "target") == 0))
      {
        arrow_target = ast_childidx(cur, 4);
        break;
      }
      for(ast_t* ch = ast_child(cur); ch != NULL; ch = ast_sibling(ch))
        stack.push_back(ch);
    }
    ASSERT_NE((void*)NULL, arrow_target);
    ASSERT_EQ(TK_ARROW, ast_id(arrow_target));
    ast_t* res_arrow = newref_target_type(arrow_target, NULL, &opt);
    ASSERT_NE((void*)NULL, res_arrow);
    ASSERT_EQ(TK_NOMINAL, ast_id(res_arrow));
    EXPECT_EQ(TK_ISO, type_cap(res_arrow));
    EXPECT_EQ(TK_EPHEMERAL, type_eph(res_arrow));
    ast_free_unattached(res_arrow);

    ast_t* inner_view = type_of("inner_view");
    ast_t* inner_obj_b = type_of("inner_obj_b");
    ast_t* obj_b = type_of("obj_b");
    ast_t* inner_b = type_of("inner_b");
    ASSERT_NE((void*)NULL, inner_view);
    ASSERT_NE((void*)NULL, inner_obj_b);
    ASSERT_NE((void*)NULL, obj_b);
    ASSERT_NE((void*)NULL, inner_b);
    EXPECT_EQ(TK_VAL, type_cap(obj_b));
    ast_t* res_obj = newref_target_type(inner_view, inner_view, &opt);
    ASSERT_NE((void*)NULL, res_obj);
    ASSERT_EQ(TK_NOMINAL, ast_id(res_obj));
    EXPECT_EQ(TK_VAL, type_cap(res_obj));
    ast_t* obj_arg = ast_child(ast_childidx(res_obj, 2));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(obj_arg));
    EXPECT_EQ(ast_data(inner_obj_b), ast_data(obj_arg));
    EXPECT_EQ(TK_VAL, type_cap(obj_arg));
    ast_free_unattached(res_obj);

    // Ambiguous-origin restoration: outer obj_b and inner iftype-narrowed
    // inner_b share one unwrapped temporary; restoration must bind back to
    // obj_b rather than leaving a freed temp pointer.
    ast_t* amb_pair = ast_from(obj_b, TK_TUPLETYPE);
    ast_append(amb_pair, ast_dup(obj_b));
    ast_append(amb_pair, ast_dup(inner_b));
    ast_t* res_amb = viewpoint_with_declared_typeparams(amb_pair, NULL, NULL,
      [](ast_t* decl_copy, void*) -> ast_t* { return ast_dup(decl_copy); },
      NULL);
    ASSERT_NE((void*)NULL, res_amb);
    ast_t* amb0 = ast_child(res_amb);
    ast_t* amb1 = ast_sibling(amb0);
    EXPECT_EQ(ast_data(obj_b), ast_data(amb0));
    EXPECT_EQ(ast_data(obj_b), ast_data(amb1));
    ast_free_unattached(res_amb);
    ast_free_unattached(amb_pair);

    auto inspect_declared = [](ast_t* ref, token_id* out_cap,
      token_id* out_eph, ast_t** out_def, bool* out_is_temp = NULL)
    {
      struct cap_probe_t
      {
        token_id cap;
        token_id eph;
        ast_t* def;
        bool is_temp;
      } probe = {TK_NONE, TK_NONE, NULL, false};

      ast_t* r = viewpoint_with_declared_typeparams(ref, NULL, NULL,
        [](ast_t* decl_copy, void* env) -> ast_t*
        {
          cap_probe_t* p = (cap_probe_t*)env;
          p->cap = type_cap(decl_copy);
          p->eph = type_eph(decl_copy);
          p->def = (ast_t*)ast_data(decl_copy);
          p->is_temp = (p->def != NULL) && typeparam_is_temporary(p->def);
          return NULL;
        },
        &probe);
      EXPECT_EQ((void*)NULL, r);
      *out_cap = probe.cap;
      *out_eph = probe.eph;

      if(out_def != NULL)
        *out_def = probe.def;

      if(out_is_temp != NULL)
        *out_is_temp = probe.is_temp;
    };

    // Guarded object literal with star-constrained parameter narrowed to val:
    // declared caps still include ephemeral iso^/trn^, so whole-type ^ strip
    // is needed on A->A while written A val stays val.
    ast_t* obj_star_a = type_of("obj_star_a");
    ast_t* obj_written_val = type_of("obj_written_val");
    ASSERT_NE((void*)NULL, obj_star_a);
    ASSERT_NE((void*)NULL, obj_written_val);
    token_id w_cap = TK_NONE;
    token_id w_eph = TK_NONE;
    inspect_declared(obj_written_val, &w_cap, &w_eph, NULL);
    EXPECT_EQ(TK_VAL, w_cap);
    EXPECT_EQ(TK_NONE, w_eph);
    ast_t* obj_written_arrow = ast_from(obj_written_val, TK_ARROW);
    ast_append(obj_written_arrow, ast_dup(obj_written_val));
    ast_append(obj_written_arrow, ast_dup(obj_written_val));
    EXPECT_FALSE(viewpoint_arrow_takes_whole_eph(obj_written_arrow,
      CAP_EPH_STRIP, &opt));
    ast_free_unattached(obj_written_arrow);
    ast_t* obj_star_arrow = ast_from(obj_star_a, TK_ARROW);
    ast_append(obj_star_arrow, ast_dup(obj_star_a));
    ast_append(obj_star_arrow, ast_dup(obj_star_a));
    EXPECT_TRUE(viewpoint_arrow_takes_whole_eph(obj_star_arrow, CAP_EPH_STRIP,
      &opt));
    ast_free_unattached(obj_star_arrow);

    // Direct rebind from inner iftype narrowing to unwrapped object-literal
    // temp preserves `!` when the object literal narrowed to Key #any, and
    // possible_caps_rec unwraps synthesized guard constraints on the left
    // side of a viewpoint arrow (both unwrapping Key val -> Key #send* and
    // replaying double `!` to `#alias`).
    ast_t* obj_inner_iso_bang = type_of("obj_inner_iso_bang");
    ASSERT_NE((void*)NULL, obj_inner_iso_bang);
    token_id oib_cap = TK_NONE;
    token_id oib_eph = TK_NONE;
    bool oib_is_temp = false;
    inspect_declared(obj_inner_iso_bang, &oib_cap, &oib_eph, NULL,
      &oib_is_temp);
    EXPECT_TRUE(oib_is_temp);
    EXPECT_EQ(TK_CAP_ANY, oib_cap);
    EXPECT_EQ(TK_NONE, oib_eph);
    ast_t* oib_restored = viewpoint_with_declared_typeparams(obj_inner_iso_bang,
      NULL, NULL,
      [](ast_t* decl_copy, void*) -> ast_t* { return ast_dup(decl_copy); },
      NULL);
    ASSERT_NE((void*)NULL, oib_restored);
    EXPECT_EQ(TK_ISO, type_cap(oib_restored));
    EXPECT_EQ(TK_ALIASED, type_eph(oib_restored));
    ast_free_unattached(oib_restored);
    // Declared `A!` under `Key #any*` is `#any` (still includes iso/trn).
    ast_t* oib_arrow = ast_from(obj_inner_iso_bang, TK_ARROW);
    ast_append(oib_arrow, ast_dup(obj_inner_iso_bang));
    ast_append(oib_arrow, ast_dup(obj_written_val));
    EXPECT_TRUE(viewpoint_arrow_takes_whole_eph(oib_arrow, CAP_EPH_STRIP,
      &opt));
    ast_free_unattached(oib_arrow);

    ast_t* oib_plain = type_of("oib_plain");
    ast_t* oib_bang2 = type_of("oib_bang2");
    ASSERT_NE((void*)NULL, oib_plain);
    ASSERT_NE((void*)NULL, oib_bang2);
    ast_t* oib_bang2_ref = (ast_id(oib_bang2) == TK_TYPEALIASREF) ?
      typealias_unfold(oib_bang2) : ast_dup(oib_bang2);
    ASSERT_NE((void*)NULL, oib_bang2_ref);
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(oib_bang2_ref));
    ast_t* oib_plain_arrow = ast_from(oib_plain, TK_ARROW);
    ast_append(oib_plain_arrow, ast_dup(oib_plain));
    ast_append(oib_plain_arrow, ast_dup(obj_written_val));
    EXPECT_TRUE(viewpoint_arrow_takes_whole_eph(oib_plain_arrow,
      CAP_EPH_STRIP, &opt));
    ast_free_unattached(oib_plain_arrow);
    ast_t* oib_bang2_arrow = ast_from(oib_bang2_ref, TK_ARROW);
    ast_append(oib_bang2_arrow, oib_bang2_ref);
    ast_append(oib_bang2_arrow, ast_dup(obj_written_val));
    EXPECT_FALSE(viewpoint_arrow_takes_whole_eph(oib_bang2_arrow,
      CAP_EPH_STRIP, &opt));
    ast_free_unattached(oib_bang2_arrow);

    ast_t* unused_trans_b = type_of("unused_trans_b");
    ast_t* used_trans_c = type_of("used_trans_c");
    ASSERT_NE((void*)NULL, unused_trans_b);
    ASSERT_NE((void*)NULL, used_trans_c);
    token_id utb_cap = TK_NONE;
    token_id utb_eph = TK_NONE;
    ast_t* utb_def = NULL;
    bool utb_is_temp = true;
    inspect_declared(unused_trans_b, &utb_cap, &utb_eph, &utb_def,
      &utb_is_temp);
    EXPECT_FALSE(utb_is_temp);
    EXPECT_EQ(ast_data(unused_trans_b), utb_def);
    token_id utc_cap = TK_NONE;
    token_id utc_eph = TK_NONE;
    bool utc_is_temp = false;
    inspect_declared(used_trans_c, &utc_cap, &utc_eph, NULL, &utc_is_temp);
    EXPECT_TRUE(utc_is_temp);

    // Exercise heap growth past inline table capacity.
    ast_t* heap_target = type_of("heap_target");
    ASSERT_NE((void*)NULL, heap_target);
    ast_t* res_heap = newref_target_type(heap_target, NULL, &opt);
    ASSERT_NE((void*)NULL, res_heap);
    ASSERT_EQ(TK_NOMINAL, ast_id(res_heap));
    EXPECT_EQ(TK_VAL, type_cap(res_heap));
    ast_t* heap_args = ast_childidx(res_heap, 2);
    ASSERT_EQ(TK_TYPEARGS, ast_id(heap_args));
    EXPECT_EQ(9u, ast_childcount(heap_args));

    for(ast_t* ha = ast_child(heap_args); ha != NULL; ha = ast_sibling(ha))
    {
      ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ha));
      EXPECT_EQ(TK_VAL, type_cap(ha));
    }

    ast_free_unattached(res_heap);

    ast_t* isect_gen_target = type_of("isect_gen_target");
    ASSERT_NE((void*)NULL, isect_gen_target);
    ast_t* ig_narrowed_b = ast_child(ast_childidx(ast_child(isect_gen_target),
      2));
    ast_t* res_ig = newref_target_type(isect_gen_target, NULL, &opt);
    ASSERT_NE((void*)NULL, res_ig);
    ASSERT_EQ(TK_NOMINAL, ast_id(res_ig));
    EXPECT_STREQ("GenSubI", ast_name(ast_childidx(res_ig, 1)));
    EXPECT_EQ(TK_VAL, type_cap(res_ig));
    ast_t* ig_arg = ast_child(ast_childidx(res_ig, 2));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ig_arg));
    EXPECT_EQ(ast_data(ig_narrowed_b), ast_data(ig_arg));
    EXPECT_EQ(TK_VAL, type_cap(ig_arg));
    ast_free_unattached(res_ig);

    // Restoring a narrowed type parameter must not rewrite an un-narrowed
    // reference to the same root parameter in an unused type-alias argument.
    ast_t* narrowed_b = type_of("narrowed_b");
    ast_t* unused_pair = type_of("unused_pair");
    ast_t* b_root = type_of("b_root");
    ASSERT_NE((void*)NULL, narrowed_b);
    ASSERT_NE((void*)NULL, unused_pair);
    ASSERT_NE((void*)NULL, b_root);
    ast_t* unused_tuple = ast_from(narrowed_b, TK_TUPLETYPE);
    ast_append(unused_tuple, ast_dup(narrowed_b));
    ast_append(unused_tuple, ast_dup(unused_pair));
    ast_t* res_unused = viewpoint_with_declared_typeparams(unused_tuple, NULL,
      NULL,
      [](ast_t* decl_copy, void*) -> ast_t* { return ast_dup(decl_copy); },
      NULL);
    ASSERT_NE((void*)NULL, res_unused);
    ast_t* ru0 = ast_child(res_unused);
    ast_t* ru1 = ast_sibling(ru0);
    EXPECT_EQ(ast_data(narrowed_b), ast_data(ru0));
    ast_t* ru1_unused_arg = ast_sibling(ast_child(ast_childidx(ru1, 1)));
    EXPECT_EQ(ast_data(b_root), ast_data(ru1_unused_arg));
    ast_free_unattached(res_unused);
    ast_free_unattached(unused_tuple);

    // Non-temporary ambiguous-origin restoration: mixing un-narrowed b_root
    // and narrowed_b in either order leaves both bound to b_root.
    for(int order = 0; order < 2; order++)
    {
      ast_t* mix = ast_from(b_root, TK_TUPLETYPE);
      ast_append(mix, ast_dup(order == 0 ? b_root : narrowed_b));
      ast_append(mix, ast_dup(order == 0 ? narrowed_b : b_root));
      ast_t* res_mix = viewpoint_with_declared_typeparams(mix, NULL, NULL,
        [](ast_t* decl_copy, void*) -> ast_t* { return ast_dup(decl_copy); },
        NULL);
      ASSERT_NE((void*)NULL, res_mix);
      ast_t* m0 = ast_child(res_mix);
      ast_t* m1 = ast_sibling(m0);
      EXPECT_EQ(ast_data(b_root), ast_data(m0));
      EXPECT_EQ(ast_data(b_root), ast_data(m1));
      ast_free_unattached(res_mix);
      ast_free_unattached(mix);
    }

    ast_t* target = type_of("restored_target");
    ASSERT_NE((void*)NULL, target);
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(target));
    ast_t* res = newref_target_type(target, NULL, &opt);
    ASSERT_NE((void*)NULL, res);
    ASSERT_EQ(TK_NOMINAL, ast_id(res));
    EXPECT_EQ(TK_VAL, type_cap(res));
    ast_t* arg0 = ast_child(ast_childidx(res, 2));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(arg0));
    EXPECT_EQ(TK_VAL, type_cap(arg0));
    ast_free_unattached(res);

    ast_t* box_target = type_of("written_box");
    ASSERT_NE((void*)NULL, box_target);
    ast_t* res_box = newref_target_type(box_target, NULL, &opt);
    ASSERT_NE((void*)NULL, res_box);
    ast_t* box_arg = ast_child(ast_childidx(res_box, 2));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(box_arg));
    EXPECT_EQ(TK_BOX, type_cap(box_arg));
    ast_free_unattached(res_box);

    ast_t* explicit_val = type_of("explicit_val");
    ASSERT_NE((void*)NULL, explicit_val);
    token_id exp_cap = TK_NONE;
    token_id exp_eph = TK_NONE;
    ast_t* exp_def = NULL;
    inspect_declared(explicit_val, &exp_cap, &exp_eph, &exp_def);
    EXPECT_NE(ast_data(explicit_val), exp_def);
    EXPECT_EQ(TK_VAL, exp_cap);

    ast_t* star_iso_target = type_of("star_to_iso");
    ASSERT_NE((void*)NULL, star_iso_target);
    ast_t* res_star = newref_target_type(star_iso_target, NULL, &opt);
    ASSERT_NE((void*)NULL, res_star);
    ast_t* star_arg = ast_child(ast_childidx(res_star, 2));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(star_arg));
    EXPECT_EQ(TK_ISO, type_cap(star_arg));
    EXPECT_EQ(TK_ALIASED, type_eph(star_arg));
    ast_free_unattached(res_star);

    ast_t* star_val_target = type_of("star_to_val");
    ASSERT_NE((void*)NULL, star_val_target);
    ast_t* res_star_val = newref_target_type(star_val_target, NULL, &opt);
    ASSERT_NE((void*)NULL, res_star_val);
    ast_t* star_val_arg = ast_child(ast_childidx(res_star_val, 2));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(star_val_arg));
    EXPECT_EQ(TK_VAL, type_cap(star_val_arg));
    EXPECT_EQ(TK_NONE, type_eph(star_val_arg));
    ast_free_unattached(res_star_val);

    auto roundtrip_declared = [](ast_t* ref)
    {
      ast_t* res = viewpoint_with_declared_typeparams(ref, NULL, NULL,
        [](ast_t* decl_copy, void*) -> ast_t* { return ast_dup(decl_copy); },
        NULL);
      ASSERT_NE((void*)NULL, res);
      EXPECT_EQ(ast_data(ref), ast_data(res));
      EXPECT_EQ(type_cap(ref), type_cap(res));
      EXPECT_EQ(type_eph(ref), type_eph(res));
      ast_free_unattached(res);
    };

    ast_t* star_send_plain = type_of("star_send_plain");
    ASSERT_NE((void*)NULL, star_send_plain);
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(star_send_plain));
    token_id dsp_cap = TK_NONE;
    token_id dsp_eph = TK_NONE;
    ast_t* dsp_def = NULL;
    inspect_declared(star_send_plain, &dsp_cap, &dsp_eph, &dsp_def);
    EXPECT_NE(ast_data(star_send_plain), dsp_def);
    EXPECT_EQ(TK_CAP_ANY_STAR, dsp_cap);
    EXPECT_EQ(TK_NONE, dsp_eph);
    roundtrip_declared(star_send_plain);

    ast_t* star_send = type_of("star_send_bang");
    ASSERT_NE((void*)NULL, star_send);
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(star_send));
    token_id ds_cap = TK_NONE;
    token_id ds_eph = TK_NONE;
    ast_t* ds_def = NULL;
    inspect_declared(star_send, &ds_cap, &ds_eph, &ds_def);
    EXPECT_NE(ast_data(star_send), ds_def);
    EXPECT_EQ(TK_CAP_ANY, ds_cap);
    EXPECT_EQ(TK_NONE, ds_eph);
    roundtrip_declared(star_send);

    ast_t* star_send2 = type_of("star_send_bang2");
    ASSERT_NE((void*)NULL, star_send2);
    ast_t* star_send2_ref = (ast_id(star_send2) == TK_TYPEALIASREF) ?
      typealias_unfold(star_send2) : ast_dup(star_send2);
    ASSERT_NE((void*)NULL, star_send2_ref);
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(star_send2_ref));
    EXPECT_EQ(TK_CAP_SHARE, type_cap(star_send2_ref));
    EXPECT_EQ(TK_NONE, type_eph(star_send2_ref));
    token_id ds2_cap = TK_NONE;
    token_id ds2_eph = TK_NONE;
    ast_t* ds2_def = NULL;
    inspect_declared(star_send2_ref, &ds2_cap, &ds2_eph, &ds2_def);
    EXPECT_NE(ast_data(star_send2_ref), ds2_def);
    EXPECT_EQ(TK_CAP_ALIAS, ds2_cap);
    EXPECT_EQ(TK_NONE, ds2_eph);
    roundtrip_declared(star_send2_ref);
    ast_free_unattached(star_send2_ref);

    // Direct double-aliased star capset (empty cap_series with TK_ALIASED)
    // preserves both `!` steps across declared rebinding.
    ast_t* direct_bang2 = ast_dup(star_send);
    type_clear_changes(direct_bang2);
    ast_setid(ast_childidx(direct_bang2, 1), TK_CAP_SEND);
    type_set_eph(direct_bang2, TK_ALIASED);
    EXPECT_EQ(TK_CAP_SEND, type_cap(direct_bang2));
    EXPECT_EQ(TK_ALIASED, type_eph(direct_bang2));
    token_id db2_cap = TK_NONE;
    token_id db2_eph = TK_NONE;
    ast_t* db2_def = NULL;
    inspect_declared(direct_bang2, &db2_cap, &db2_eph, &db2_def);
    EXPECT_NE(ast_data(direct_bang2), db2_def);
    EXPECT_EQ(TK_CAP_ALIAS, db2_cap);
    EXPECT_EQ(TK_NONE, db2_eph);
    ast_free_unattached(direct_bang2);

    ast_t* star_send_eph = type_of("star_send_eph");
    ASSERT_NE((void*)NULL, star_send_eph);
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(star_send_eph));
    token_id dse_cap = TK_NONE;
    token_id dse_eph = TK_NONE;
    ast_t* dse_def = NULL;
    inspect_declared(star_send_eph, &dse_cap, &dse_eph, &dse_def);
    EXPECT_NE(ast_data(star_send_eph), dse_def);
    EXPECT_EQ(TK_CAP_ANY, dse_cap);
    EXPECT_EQ(TK_EPHEMERAL, dse_eph);
    roundtrip_declared(star_send_eph);

    ast_t* star_send_eph_bang = type_of("star_send_eph_bang");
    ASSERT_NE((void*)NULL, star_send_eph_bang);
    ast_t* sseb_ref = (ast_id(star_send_eph_bang) == TK_TYPEALIASREF) ?
      typealias_unfold(star_send_eph_bang) : ast_dup(star_send_eph_bang);
    ASSERT_NE((void*)NULL, sseb_ref);
    token_id dseb_cap = TK_NONE;
    token_id dseb_eph = TK_NONE;
    ast_t* dseb_def = NULL;
    inspect_declared(sseb_ref, &dseb_cap, &dseb_eph, &dseb_def);
    EXPECT_NE(ast_data(sseb_ref), dseb_def);
    EXPECT_EQ(TK_CAP_ANY, dseb_cap);
    EXPECT_EQ(TK_NONE, dseb_eph);
    roundtrip_declared(sseb_ref);
    ast_free_unattached(sseb_ref);

    ast_t* star_bang2_view = type_of("star_bang2_view");
    ASSERT_NE((void*)NULL, star_bang2_view);
    ast_t* res_bang2 = newref_target_type(star_bang2_view, NULL, &opt);
    ASSERT_NE((void*)NULL, res_bang2);
    ast_t* bang2_arg = ast_child(ast_childidx(res_bang2, 2));
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(bang2_arg));
    ast_t* bang2_unfolded = typealias_unfold(bang2_arg);
    ASSERT_NE((void*)NULL, bang2_unfolded);
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(bang2_unfolded));
    EXPECT_EQ(TK_CAP_SHARE, type_cap(bang2_unfolded));
    EXPECT_EQ(TK_NONE, type_eph(bang2_unfolded));
    ast_free_unattached(bang2_unfolded);
    ast_free_unattached(res_bang2);
  }
}

TEST_F(RecoverTest, CanAutoRecover_AliasDagInBoundedTime)
{
  {
    std::string src =
      "class Foo\n"
      "  new ref create() => None\n"
      "type A0 is Foo val\n";

    for(int i = 1; i <= 40; i++)
    {
      std::string prev = "A" + std::to_string(i - 1);
      src += "type A" + std::to_string(i) + " is (" + prev + " | " +
        prev + ")\n";
    }

    src +=
      "primitive P\n"
      "  fun f(): A40 => Foo\n";

    SCOPED_TRACE("A40_union_dag");
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  {
    std::string src =
      "trait SubI\n"
      "class Foo is SubI\n"
      "  new ref create() => None\n"
      "type B0 is SubI val\n";

    for(int i = 1; i <= 40; i++)
    {
      std::string prev = "B" + std::to_string(i - 1);
      src += "type B" + std::to_string(i) + " is (" + prev + " & " +
        prev + ")\n";
    }

    src +=
      "primitive P\n"
      "  fun f(): B40 => Foo\n";

    SCOPED_TRACE("B40_isect_dag");
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  {
    std::string src =
      "class Boxed\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "type C0[T: Boxed #read] is T->Foo ref\n";

    for(int i = 1; i <= 40; i++)
    {
      std::string prev = "C" + std::to_string(i - 1) + "[T]";
      src += "type C" + std::to_string(i) + "[T: Boxed #read] is (" +
        prev + " | " + prev + ")\n";
    }

    src +=
      "primitive P\n"
      "  fun f[T: Boxed #read](y: C40[T]): C40[T] =>\n"
      "    iftype T <: Boxed val then Foo else y end\n";

    SCOPED_TRACE("C40_viewpoint_dag");
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  {
    std::string src =
      "class Foo\n"
      "  new ref create() => None\n"
      "type P0 is (Foo val, Foo val)\n";

    for(int i = 1; i <= 30; i++)
    {
      std::string prev = "P" + std::to_string(i - 1);
      src += "type P" + std::to_string(i) + " is (" + prev + ", " +
        prev + ")\n";
    }

    src +=
      "primitive P\n"
      "  fun f(): (P30 | Any val) => Foo\n";

    SCOPED_TRACE("P30_tuple_dag");
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  {
    std::string src =
      "class Key\n"
      "class GenFoo[X]\n"
      "  new ref create() => None\n"
      "class C[T0: Key #read";

    for(int i = 1; i <= 30; i++)
    {
      std::string prev = "T" + std::to_string(i - 1);
      src += ", T" + std::to_string(i) + ": (" + prev + " & " + prev + ")";
    }

    src +=
      "]\n"
      "  fun f(): GenFoo[T30] val => GenFoo[T30]\n";

    SCOPED_TRACE("T30_constraint_dag");
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(RecoverTest, CantAutoRecover_DeclaredUnsatisfiableTarget)
{
  const char* cases[] = {
    // Undecided declared constraint satisfiability blocks auto-recovery on
    // both narrowed and declared paths.
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Undecided is (Impl val & GrowTwo[U8] val)\n"
    "type AliasView[X: Impl #read] is X->Foo ref\n"
    "primitive P\n"
    "  fun f[A: Undecided, B: (A & Impl val)](): AliasView[B] => Foo\n",
    // Bare TK_ARROW undecided-constraint check on the narrowed path.
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "class G[A: (Impl #read & GrowTwo[U8] #read), B: (A & Impl #read)]\n"
    "  fun f(y: B->Foo ref): B->Foo ref =>\n"
    "    iftype B <: Impl val then Foo else y end\n",
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class GenFoo[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[A: (Impl #any & GrowTwo[U8] #any),\n"
    "    B: (A & (Impl trn | Impl ref))](): B->GenFoo[B] iso^\n"
    "  =>\n"
    "    GenFoo[B]\n",
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasIso[X: Impl #any] is X->Foo iso^\n"
    "primitive P\n"
    "  fun f[A: (Impl #any & GrowTwo[U8] #any),\n"
    "    B: (A & (Impl trn | Impl ref))](): ((AliasIso[B], U8) | Any val)\n"
    "  =>\n"
    "    Foo\n",
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[A: (Impl #any & GrowTwo[U8] #any),\n"
    "    B: (A & (Impl trn | Impl ref))](): ((B->Foo iso^, U8) | Any val)\n"
    "  =>\n"
    "    Foo\n",
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Undecided is (Impl val & GrowTwo[U8] val)\n"
    "type Bang[X] is X!\n"
    "type AliasView[X: Impl #read] is X->Foo ref\n"
    "primitive P\n"
    "  fun f[A: Undecided, B: (A & Impl val)](): Bang[AliasView[B]] => Foo\n"
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "function body isn't the result type");
  }

  {
    const char* undec_src =
      "class W[A]\n"
      "interface GrowTwo[A]\n"
      "  fun f(): GrowTwo[W[A]]\n"
      "interface GrowThree[A]\n"
      "  fun f(): GrowThree[W[A]]\n"
      "class Impl\n"
      "  fun f(): GrowThree[W[U8]] => f()\n"
      "class Key\n"
      "class Boxed\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "class GenFoo[X]\n"
      "  new ref create() => None\n"
      "type Id[X] is X\n"
      "type Undecided is (Impl val & GrowTwo[U8] val)\n"
      "type AliasView[X: Impl #read] is X->Foo ref\n"
      "type AliasIgnore[X, Y] is X\n"
      "primitive P\n"
      "  fun f[A: Undecided, B: (A & Impl val), U: (Key val & Boxed val),\n"
      "    U2: (Key #read & Boxed #read), T: (Boxed iso | Boxed trn),\n"
      "    S: (Boxed iso | Boxed ref), TRead: Boxed #read](\n"
      "    v: AliasView[B], ign: AliasIgnore[Foo val, U],\n"
      "    mixed: (B | U), id_u: Id[U], foo_val: Foo val,\n"
      "    gen_id_u: GenFoo[Id[U]] val, t_eph: T^, pair: (Foo ref, U2),\n"
      "    e_param: (Boxed iso^ | Boxed iso), foo_ref: Foo ref,\n"
      "    s_eph: S^, foo_iso: Foo iso,\n"
      "    any_val: Any val, val_u2: val->U2, tread_foo: TRead->Foo ref)\n"
      "  =>\n"
      "    None\n";
    TearDown();
    SetUp();
    TEST_COMPILE(undec_src);

    ast_t* target = type_of("v");
    ast_t* ign = type_of("ign");
    ast_t* mixed = type_of("mixed");
    ast_t* id_u = type_of("id_u");
    ast_t* foo_val = type_of("foo_val");
    ast_t* gen_id_u = type_of("gen_id_u");
    ast_t* t_eph = type_of("t_eph");
    ast_t* pair = type_of("pair");
    ast_t* e_param = type_of("e_param");
    ast_t* foo_ref = type_of("foo_ref");
    ast_t* s_eph = type_of("s_eph");
    ast_t* foo_iso = type_of("foo_iso");
    ast_t* any_val = type_of("any_val");
    ast_t* val_u2 = type_of("val_u2");
    ast_t* tread_foo = type_of("tread_foo");
    ASSERT_NE((void*)NULL, target);
    ASSERT_NE((void*)NULL, ign);
    ASSERT_NE((void*)NULL, mixed);
    ASSERT_NE((void*)NULL, id_u);
    ASSERT_NE((void*)NULL, foo_val);
    ASSERT_NE((void*)NULL, gen_id_u);
    ASSERT_NE((void*)NULL, t_eph);
    ASSERT_NE((void*)NULL, pair);
    ASSERT_NE((void*)NULL, e_param);
    ASSERT_NE((void*)NULL, foo_ref);
    ASSERT_NE((void*)NULL, s_eph);
    ASSERT_NE((void*)NULL, foo_iso);
    ASSERT_NE((void*)NULL, any_val);
    ASSERT_NE((void*)NULL, val_u2);
    ASSERT_NE((void*)NULL, tread_foo);
    opt.check.undecided_caps = false;
    EXPECT_EQ(GUARD_REL_INDETERMINATE,
      type_has_unsatisfiable_typeparam(target, NULL, &opt));
    EXPECT_FALSE(opt.check.undecided_caps);
    opt.check.undecided_caps = true;
    EXPECT_EQ(GUARD_REL_NO,
      type_has_unsatisfiable_typeparam(ign, NULL, &opt));
    EXPECT_TRUE(opt.check.undecided_caps);
    ast_t* res_keep_flag = newref_target_type(foo_val, NULL, &opt);
    ASSERT_NE((void*)NULL, res_keep_flag);
    EXPECT_TRUE(opt.check.undecided_caps);
    ast_free_unattached(res_keep_flag);
    opt.check.undecided_caps = false;
    EXPECT_EQ(GUARD_REL_INDETERMINATE,
      type_has_unsatisfiable_typeparam(target, NULL, NULL));
    EXPECT_EQ(GUARD_REL_NO,
      type_has_unsatisfiable_typeparam(ign, NULL, &opt));
    EXPECT_EQ(GUARD_REL_YES,
      type_has_unsatisfiable_typeparam(mixed, NULL, &opt));

    ast_t* res = newref_target_type(target, NULL, &opt);
    EXPECT_EQ((void*)NULL, res);
    EXPECT_FALSE(opt.check.undecided_caps);
    ast_free_unattached(res);

    // Unreduced `Id[U]->Foo val` is rejected both alone and after `Id[U]`
    // appears outside a viewpoint in `(GenFoo[Id[U]] val | Id[U]->Foo val)`.
    ast_t* id_arrow = ast_from(id_u, TK_ARROW);
    ast_append(id_arrow, ast_dup(id_u));
    ast_append(id_arrow, ast_dup(foo_val));
    ast_t* res_id_arrow = newref_target_type(id_arrow, NULL, &opt);
    EXPECT_EQ((void*)NULL, res_id_arrow);
    ast_free_unattached(res_id_arrow);

    ast_t* two_slot_u = ast_from(gen_id_u, TK_UNIONTYPE);
    ast_append(two_slot_u, ast_dup(gen_id_u));
    ast_append(two_slot_u, id_arrow);
    ast_t* res_two_slot = newref_target_type(two_slot_u, NULL, &opt);
    EXPECT_EQ((void*)NULL, res_two_slot);
    ast_free_unattached(res_two_slot);
    ast_free_unattached(two_slot_u);

    // A distributed tuple element with a declared-unsatisfiable sibling in its
    // view context is rejected even when left and right sides are satisfiable.
    ast_t* ctx_pair = viewpoint_type(t_eph, pair, &opt);
    ASSERT_NE((void*)NULL, ctx_pair);
    ASSERT_EQ(TK_TUPLETYPE, ast_id(ctx_pair));
    ast_t* ctx_elem = ast_child(ctx_pair);
    ASSERT_EQ(TK_ARROW, ast_id(ctx_elem));
    ASSERT_NE((void*)NULL, ast_arrow_view_ctx(ctx_elem));
    EXPECT_EQ(GUARD_REL_YES,
      type_has_unsatisfiable_typeparam(ctx_elem, NULL, &opt));
    ast_t* res_ctx = newref_target_type(ctx_elem, NULL, &opt);
    EXPECT_EQ((void*)NULL, res_ctx);
    ast_free_unattached(res_ctx);
    ast_free_unattached(ctx_pair);

    // Opening `(Boxed iso^ | Boxed iso)->Foo ref` yields `(Foo iso^ | Foo iso)`
    // which folds to `Foo iso`.
    ast_t* eph_arrow = ast_from(e_param, TK_ARROW);
    ast_append(eph_arrow, ast_dup(e_param));
    ast_append(eph_arrow, ast_dup(foo_ref));
    ast_t* res_eph = newref_target_type(eph_arrow, NULL, &opt);
    ASSERT_NE((void*)NULL, res_eph);
    ASSERT_EQ(TK_NOMINAL, ast_id(res_eph));
    EXPECT_EQ(TK_ISO, type_cap(res_eph));
    EXPECT_EQ(TK_NONE, type_eph(res_eph));
    ast_free_unattached(res_eph);
    ast_free_unattached(eph_arrow);

    // A non-union origin with the same capability and differing ephemerality
    // (`iso^` vs `iso` on `S^->Foo iso` with `S: (Boxed iso | Boxed ref)`)
    // is not a uniform viewpoint capability.
    ast_t* star_eph_arrow = ast_from(s_eph, TK_ARROW);
    ast_append(star_eph_arrow, ast_dup(s_eph));
    ast_append(star_eph_arrow, ast_dup(foo_iso));
    ast_t* res_star_eph = newref_target_type(star_eph_arrow, NULL, &opt);
    EXPECT_EQ((void*)NULL, res_star_eph);
    ast_free_unattached(res_star_eph);
    ast_free_unattached(star_eph_arrow);

    // Compacted viewpoint bounds (cap_series ending in CAPENTRY_VIEW_UPPER)
    // on TK_TYPEPARAMREF and TK_NOMINAL must not be flattened in unions.
    ast_t* upper_tp = viewpoint_upper(val_u2, &opt);
    ASSERT_NE((void*)NULL, upper_tp);
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(upper_tp));
    ast_t* union_upper_tp = ast_from(upper_tp, TK_UNIONTYPE);
    ast_append(union_upper_tp, upper_tp);
    ast_append(union_upper_tp, ast_dup(any_val));
    ast_t* res_upper_tp = newref_target_type(union_upper_tp, NULL, &opt);
    EXPECT_EQ((void*)NULL, res_upper_tp);
    ast_free_unattached(res_upper_tp);
    ast_free_unattached(union_upper_tp);

    ast_t* upper_nom = viewpoint_upper(tread_foo, &opt);
    ASSERT_NE((void*)NULL, upper_nom);
    ASSERT_EQ(TK_NOMINAL, ast_id(upper_nom));
    ast_t* union_upper_nom = ast_from(upper_nom, TK_UNIONTYPE);
    ast_append(union_upper_nom, upper_nom);
    ast_append(union_upper_nom, ast_dup(any_val));
    ast_t* res_upper_nom = newref_target_type(union_upper_nom, NULL, &opt);
    EXPECT_EQ((void*)NULL, res_upper_nom);
    ast_free_unattached(res_upper_nom);
    ast_free_unattached(union_upper_nom);
  }

  // Direct API check: unreadable declared origin B: (A & Key #any) cannot
  // simplify under declared constraints even when narrowed B <: Key val
  // satisfies AliasVal's X: Key #read constraint.
  {
    const char* unread_src =
      "class Key\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "type AliasVal[X: Key #read] is X->Foo val\n"
      "class G[A: Key #any, B: (A & Key #any)]\n"
      "  fun f(v: Foo val) =>\n"
      "    iftype B <: Key val then\n"
      "      iftype A <: Key iso then\n"
      "        let unreadable_decl: AliasVal[B] = v\n"
      "        None\n"
      "      end\n"
      "    end\n";
    TearDown();
    SetUp();
    TEST_COMPILE(unread_src);

    ast_t* target = type_of("unreadable_decl");
    ASSERT_NE((void*)NULL, target);
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(target));
    ast_t* res = newref_target_type(target, NULL, &opt);
    EXPECT_EQ((void*)NULL, res);
    ast_free_unattached(res);
  }
}

// Replaces the `U` in `src`, which no type argument fits, by one for which
// ponyc can't tell. Any value fits a type that names a `U` that no type argument
// fits, so compiling `src` itself doesn't show that a constructor call recovers.
static std::string with_undecided_u(const char* src)
{
  const char* const changes[][2] = {
    {"U: (Key #read & Boxed #read)",
      "U0: (Key #read & GrowTwo[U8] #read), U: (U0 & Key #read)"},
    {"class Key\n",
      "class Wrap[G]\n"
      "interface GrowTwo[G]\n"
      "  fun grow(): GrowTwo[Wrap[G]]\n"
      "interface GrowThree[G]\n"
      "  fun grow(): GrowThree[Wrap[G]]\n"
      "class Key\n"
      "  fun grow(): GrowThree[Wrap[U8]] => grow()\n"}
  };
  std::string s = src;

  for(const auto& change : changes)
  {
    size_t pos = s.find(change[0]);
    EXPECT_NE(std::string::npos, pos) << change[0] << " isn't in\n" << src;

    while(pos != std::string::npos)
    {
      s.replace(pos, strlen(change[0]), change[1]);
      pos = s.find(change[0], pos + strlen(change[1]));
    }
  }

  return s;
}

TEST_F(RecoverTest, CanAutoRecover_UndecidedViewpointInTypeArgument)
{
  const char* const cases[] = {
    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "class Sub[X] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] iso^ | Base[U->Key ref] val)\n"
    "  =>\n"
    "    Sub[U->Key ref]\n",
    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "trait Mid[X] is Base[X]\n"
    "class Leaf[X] is Mid[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Leaf[U->Key ref] iso^ | Base[U->Key ref] val)\n"
    "  =>\n"
    "    Leaf[U->Key ref]\n",
    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "class Sub1[X] is Base[X]\n"
    "  new ref create() => None\n"
    "class Sub2[X] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub1[U->Key ref] iso^ | Sub2[U->Key ref] trn^ |\n"
    "      Base[U->Key ref] val)\n"
    "  =>\n"
    "    Sub1[U->Key ref]\n",
    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "class Sub[X] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] iso^ | Base[U->Key ref] iso^ |\n"
    "      Base[U->Key ref] val)\n"
    "  =>\n"
    "    Sub[U->Key ref]\n",
    "class Key\n"
    "class Boxed\n"
    "interface BaseI[X]\n"
    "  fun f(x: X)\n"
    "class Sub[X] is BaseI[X]\n"
    "  new ref create() => None\n"
    "  fun f(x: X) => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] iso^ | BaseI[U->Key ref] val)\n"
    "  =>\n"
    "    Sub[U->Key ref]\n",
    // Multi-entry provides, trait-to-interface hop, and supertype-first order.
    "class Key\n"
    "class Boxed\n"
    "trait Other[X]\n"
    "interface BaseI[X]\n"
    "  fun f(x: X)\n"
    "trait MidT[X] is BaseI[X]\n"
    "class Sub[X] is (Other[X] & MidT[X])\n"
    "  new ref create() => None\n"
    "  fun f(x: X) => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (BaseI[U->Key ref] val | Sub[U->Key ref] iso^)\n"
    "  =>\n"
    "    Sub[U->Key ref]\n",
    // Diamond provides hierarchy.
    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "trait Left[X] is Base[X]\n"
    "trait Right[X] is Base[X]\n"
    "class Sub[X] is (Left[X] & Right[X])\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] iso^ | Base[U->Key ref] val)\n"
    "  =>\n"
    "    Sub[U->Key ref]\n",
    // SubI adds method `g`, so BaseI is not a subtype of SubI at equal cap.
    "class Key\n"
    "class Boxed\n"
    "interface BaseI[X]\n"
    "  fun f(x: X)\n"
    "interface SubI[X] is BaseI[X]\n"
    "  fun g()\n"
    "class Impl[X] is SubI[X]\n"
    "  new ref create() => None\n"
    "  fun f(x: X) => None\n"
    "  fun g() => None\n"
    "primitive P\n"
    "  fun u[U: (Key #read & Boxed #read)]():\n"
    "    (SubI[U->Key ref] val | BaseI[U->Key ref] val)\n"
    "  =>\n"
    "    Impl[U->Key ref]\n"
    "  fun i[U: (Key #read & Boxed #read)]():\n"
    "    (SubI[U->Key ref] val & BaseI[U->Key ref] val)\n"
    "  =>\n"
    "    Impl[U->Key ref]\n",
    // Equal-method-set interfaces collapse under strict subcap iso^ <: val.
    "class Key\n"
    "class Boxed\n"
    "interface BaseI[X]\n"
    "  fun f(x: X)\n"
    "interface SubI[X] is BaseI[X]\n"
    "class Impl[X] is SubI[X]\n"
    "  new ref create() => None\n"
    "  fun f(x: X) => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (SubI[U->Key ref] iso^ | BaseI[U->Key ref] val)\n"
    "  =>\n"
    "    Impl[U->Key ref]\n",
    // A class collapses to a parameterized empty interface while keeping U.
    "class Key\n"
    "class Boxed\n"
    "interface Empty[X]\n"
    "class Sub[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] iso^ | Empty[U->Key ref] val)\n"
    "  =>\n"
    "    Sub[U->Key ref]\n",
    // Package-qualified nominal typearg matches unqualified provides entry.
    "use b = \"builtin\"\n"
    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "class Sub[X] is Base[Array[X]]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] iso^ | Base[b.Array[U->Key ref]] val)\n"
    "  =>\n"
    "    Sub[U->Key ref]\n",
    "class Key\n"
    "class Boxed\n"
    "class Box[X]\n"
    "trait Base[X]\n"
    "class Sub[X] is Base[Box[X]]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] iso^ | Base[Box[U->Key ref]] val)\n"
    "  =>\n"
    "    Sub[U->Key ref]\n",
    // Aliased outer union with non-compacting #read origin.
    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "class Sub[X] is Base[X]\n"
    "  new ref create() => None\n"
    "type SubA[X: Key #read] is Sub[X->Key ref] iso^\n"
    "type BaseA[X: Key #read] is Base[X->Key ref] val\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)](): (SubA[U] | BaseA[U]) =>\n"
    "    Sub[U->Key ref]\n",
    // Aliased non-collapsing sub-union flattens into outer outer union.
    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "class Sub1[X] is Base[X]\n"
    "  new ref create() => None\n"
    "class Sub2[X] is Base[X]\n"
    "  new ref create() => None\n"
    "type Subs[X: Key #read] is\n"
    "  (Sub1[X->Key ref] iso^ | Sub2[X->Key ref] trn^)\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Subs[U] | Base[U->Key ref] val)\n"
    "  =>\n"
    "    Sub1[U->Key ref]\n",
    // Viewpoint-opened sub-union flattens into outer outer union.
    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "class Sub1[X] is Base[X]\n"
    "  new ref create() => None\n"
    "class Sub2[X] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[T: Key val, U: (Key #read & Boxed #read)]():\n"
    "    (T->(Sub1[U->Key ref] ref | Sub2[U->Key ref] ref) |\n"
    "      Base[U->Key ref] val)\n"
    "  =>\n"
    "    Sub1[U->Key ref]\n",
    "class Key\n"
    "class Boxed\n"
    "trait SuperI[X]\n"
    "trait SubI[X] is SuperI[X]\n"
    "class Foo[X] is SubI[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (SubI[U->Key ref] val & SuperI[U->Key ref] val)\n"
    "  =>\n"
    "    Foo[U->Key ref]\n",
    // Non-generic intermediate hop with supertype-first intersection order.
    "class Key\n"
    "class Boxed\n"
    "trait Base\n"
    "trait Mid is Base\n"
    "trait SubI[X] is Mid\n"
    "class Foo[X] is SubI[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Base val & SubI[U->Key ref] val)\n"
    "  =>\n"
    "    Foo[U->Key ref]\n",
    // Aliased non-collapsing sub-intersection flattens into outer intersection.
    "class Key\n"
    "class Boxed\n"
    "trait Super1[X]\n"
    "trait Super2[X]\n"
    "trait SubI[X] is (Super1[X] & Super2[X])\n"
    "class Foo[X] is SubI[X]\n"
    "  new ref create() => None\n"
    "type Supers[X: Key #read] is\n"
    "  (Super1[X->Key ref] val & Super2[X->Key ref] val)\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (SubI[U->Key ref] val & Supers[U])\n"
    "  =>\n"
    "    Foo[U->Key ref]\n",
    "class Key\n"
    "class Boxed\n"
    "trait SubI[X]\n"
    "class Foo[X] is SubI[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (SubI[U->Key ref] val & Any val)\n"
    "  =>\n"
    "    Foo[U->Key ref]\n",
    "class Key\n"
    "class Boxed\n"
    "trait BaseI[X]\n"
    "trait MidI[X] is BaseI[X]\n"
    "trait SubI[X] is MidI[X]\n"
    "class Foo[X] is SubI[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    ((SubI[U->Key ref] iso^ & MidI[U->Key ref] iso^) |\n"
    "      BaseI[U->Key ref] val)\n"
    "  =>\n"
    "    Foo[U->Key ref]\n",
    // Multi-type-parameter provides substitution with reordered arguments.
    "class Key\n"
    "class Boxed\n"
    "trait Base[A, B]\n"
    "class Sub[X, Y] is Base[Y, X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[Key val, U->Key ref] iso^ | Base[U->Key ref, Key val] val)\n"
    "  =>\n"
    "    Sub[Key val, U->Key ref]\n",
    // Recovery to iso^, trn^, iso^ & iso^, trn^ & trn^, and strict-subcap
    // equal-method-set interface union (iso^ | trn^).
    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "trait Sub[X] is Base[X]\n"
    "class Foo[X] is Sub[X]\n"
    "  new ref create() => None\n"
    "interface BaseI[X]\n"
    "  fun f(x: X)\n"
    "interface SubI[X] is BaseI[X]\n"
    "class Impl[X] is SubI[X]\n"
    "  new ref create() => None\n"
    "  fun f(x: X) => None\n"
    "primitive P\n"
    "  fun to_iso[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] iso^ | Base[U->Key ref] iso^)\n"
    "  =>\n"
    "    Foo[U->Key ref]\n"
    "  fun to_trn[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] iso^ | Base[U->Key ref] trn^)\n"
    "  =>\n"
    "    Foo[U->Key ref]\n"
    "  fun isect_iso[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] iso^ & Base[U->Key ref] iso^)\n"
    "  =>\n"
    "    Foo[U->Key ref]\n"
    "  fun isect_trn[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] trn^ & Base[U->Key ref] trn^)\n"
    "  =>\n"
    "    Foo[U->Key ref]\n"
    "  fun iface_subcap[U: (Key #read & Boxed #read)]():\n"
    "    (SubI[U->Key ref] iso^ | BaseI[U->Key ref] trn^)\n"
    "  =>\n"
    "    Impl[U->Key ref]\n",
    // The provides list of Sub has a viewpoint that changes the capability of
    // its type argument.
    "class A\n"
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "trait Base[X, Y]\n"
    "class BaseImpl[X, Y] is Base[X, Y]\n"
    "  new ref create() => None\n"
    "class Sub[T: A val, Y] is Base[T->Foo ref, Y]\n"
    "primitive P\n"
    "  fun f[T: A val, U: (Key #read & Boxed #read)]():\n"
    "    (Sub[T, U->Key ref] iso^ | Base[Foo val, U->Key ref] val)\n"
    "  =>\n"
    "    BaseImpl[Foo val, U->Key ref]\n",
    // An intersection that doesn't collapse is a subtype of the other member.
    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "trait A[X] is Base[X]\n"
    "trait B[X] is Base[X]\n"
    "class Foo[X] is (A[X] & B[X])\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    ((A[U->Key ref] iso^ & B[U->Key ref] iso^) | Base[U->Key ref] val)\n"
    "  =>\n"
    "    Foo[U->Key ref]\n",
    // Both names are the same type.
    "use b = \"builtin\"\n"
    "class Key\n"
    "class Boxed\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Array[U->Key ref] iso^ | b.Array[U->Key ref] iso^)\n"
    "  =>\n"
    "    Array[U->Key ref]\n",
    // `X val` is Key val for each capability that U can have.
    "class Key\n"
    "class Boxed\n"
    "trait Base[X, Y]\n"
    "class Sub[X, Y] is Base[X val, Y]\n"
    "class BaseImpl[X, Y] is Base[X, Y]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref, U->Key ref] iso^ | Base[Key val, U->Key ref] val)\n"
    "  =>\n"
    "    BaseImpl[Key val, U->Key ref]\n",
    // An alias that doesn't use its type parameter is the same type for each
    // type argument.
    "class Key\n"
    "class Boxed\n"
    "type Ign[Z] is Key val\n"
    "trait Base[X, Y]\n"
    "class Sub[X, Y] is Base[Ign[X], Y]\n"
    "class BaseImpl[X, Y] is Base[X, Y]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref, U->Key ref] iso^ |\n"
    "      Base[Ign[None val], U->Key ref] val)\n"
    "  =>\n"
    "    BaseImpl[Ign[None val], U->Key ref]\n",
    "class Key\n"
    "class Boxed\n"
    "type Id[Z] is Z\n"
    "trait Base[X]\n"
    "class Sub[X] is Base[Id[X]]\n"
    "class BaseImpl[X] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] iso^ | Base[Id[U->Key ref]] val)\n"
    "  =>\n"
    "    BaseImpl[Id[U->Key ref]]\n",
    "class Key\n"
    "class Boxed\n"
    "class Sub[X]\n"
    "interface Empty[X]\n"
    "class Good[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    ((Sub[U->Key ref] iso^, U8) | Empty[U->Key ref] val)\n"
    "  =>\n"
    "    Good[U->Key ref]\n"
  };

  // These name their own undecided type parameter.
  const char* const undecided_cases[] = {
    // #read keeps undecided B->Impl ref uncompacted through flatten.
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "trait Base[X]\n"
    "class Sub[X] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[A: (Impl #read & GrowTwo[U8] #read), B: (A & Impl #read)]():\n"
    "    (Sub[B->Impl ref] iso^ | Base[B->Impl ref] val)\n"
    "  =>\n"
    "    Sub[B->Impl ref]\n",
    // #read keeps undecided B->Impl ref uncompacted through flatten.
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "trait SuperI[X]\n"
    "trait SubI[X] is SuperI[X]\n"
    "class Foo[X] is SubI[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[A: (Impl #read & GrowTwo[U8] #read), B: (A & Impl #read)]():\n"
    "    (SubI[B->Impl ref] val & SuperI[B->Impl ref] val)\n"
    "  =>\n"
    "    Foo[B->Impl ref]\n",
    // `B->Box[B] ref` is a `Box[B] val` for each `B`.
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Box[X]\n"
    "class GenFoo[X]\n"
    "  new ref create() => None\n"
    "type Undecided is (Impl val & GrowTwo[U8] val)\n"
    "type AliasBox[X: Impl #read] is X->Box[X] ref\n"
    "primitive P\n"
    "  fun f[A: Undecided, B: (A & Impl val)]():\n"
    "    (GenFoo[AliasBox[B]] val | GenFoo[Box[B] val] iso^)\n"
    "  =>\n"
    "    GenFoo[Box[B] val]\n"
  };

  for(const char* src : cases)
  {
    std::string undecided = with_undecided_u(src);
    SCOPED_TRACE(undecided);
    TearDown();
    SetUp();
    TEST_COMPILE(undecided.c_str());
  }

  for(const char* src : undecided_cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src);
  }

  // A `use g` alias in BaseI's module must not shadow missing method `g`.
  {
    const char* other_src =
      "use g = \"builtin\"\n"
      "interface BaseI[X]\n"
      "  fun f(x: X)\n";
    const char* main_src =
      "use \"other\"\n"
      "class Key\n"
      "class Boxed\n"
      "interface SubI[X] is BaseI[X]\n"
      "  fun g()\n"
      "class Impl[X] is SubI[X]\n"
      "  new ref create() => None\n"
      "  fun f(x: X) => None\n"
      "  fun g() => None\n"
      "primitive P\n"
      "  fun i[U: (Key #read & Boxed #read)]():\n"
      "    (SubI[U->Key ref] val & BaseI[U->Key ref] val)\n"
      "  =>\n"
      "    Impl[U->Key ref]\n";
    TearDown();
    SetUp();
    add_module("other", other_src);
    std::string undecided = with_undecided_u(main_src);
    TEST_COMPILE(undecided.c_str());
  }

  // Only Win leads to Base. The diamonds before and after it have 2^9 paths
  // each.
  {
    std::string diamond =
      "class Key\n"
      "class Boxed\n"
      "trait Base[X]\n"
      "trait Win[X] is Base[X]\n"
      "trait D9[X]\n"
      "trait E9[X]\n";

    for(int k = 8; k >= 0; k--)
    {
      std::string next_d = "D" + std::to_string(k + 1) + "[X]";
      std::string next_e = "E" + std::to_string(k + 1) + "[X]";
      diamond += "trait DL" + std::to_string(k) + "[X] is " + next_d + "\n";
      diamond += "trait DR" + std::to_string(k) + "[X] is " + next_d + "\n";
      diamond += "trait D" + std::to_string(k) + "[X] is (DL" +
        std::to_string(k) + "[X] & DR" + std::to_string(k) + "[X])\n";
      diamond += "trait EL" + std::to_string(k) + "[X] is " + next_e + "\n";
      diamond += "trait ER" + std::to_string(k) + "[X] is " + next_e + "\n";
      diamond += "trait E" + std::to_string(k) + "[X] is (EL" +
        std::to_string(k) + "[X] & ER" + std::to_string(k) + "[X])\n";
    }

    diamond +=
      "class Sub[X] is (D0[X] & Win[X] & E0[X])\n"
      "  new ref create() => None\n"
      "primitive P\n"
      "  fun f[U: (Key #read & Boxed #read)]():\n"
      "    (Sub[U->Key ref] iso^ | Base[U->Key ref] val)\n"
      "  =>\n"
      "    Sub[U->Key ref]\n";

    TearDown();
    SetUp();
    TEST_COMPILE(with_undecided_u(diamond.c_str()).c_str());

    // A chain of 260 traits that doesn't lead to Base, before or after the
    // trait that does.
    for(const char* provides_order : { "(MidWin[X] & E0[X])",
      "(E0[X] & MidWin[X])" })
    {
      std::string dead_end_src =
        "class Key\n"
        "class Boxed\n"
        "trait Base[X]\n"
        "trait MidWin[X] is Base[X]\n"
        "trait E260[X]\n";

      for(int k = 259; k >= 0; k--)
      {
        dead_end_src += "trait E" + std::to_string(k) + "[X] is E" +
          std::to_string(k + 1) + "[X]\n";
      }

      dead_end_src +=
        std::string("class Sub[X] is ") + provides_order + "\n"
        "  new ref create() => None\n"
        "primitive P\n"
        "  fun f[U: (Key #read & Boxed #read)]():\n"
        "    (Sub[U->Key ref] iso^ | Base[U->Key ref] val)\n"
        "  =>\n"
        "    Sub[U->Key ref]\n";

      TearDown();
      SetUp();
      TEST_COMPILE(with_undecided_u(dead_end_src.c_str()).c_str());
    }
  }

  // Base is at the end of a chain of 260 traits.
  {
    std::string chain =
      "class Key\n"
      "class Boxed\n"
      "trait T260[X]\n";

    for(int k = 259; k >= 0; k--)
    {
      chain += "trait T" + std::to_string(k) + "[X] is T" +
        std::to_string(k + 1) + "[X]\n";
    }

    chain +=
      "class Sub[X] is T0[X]\n"
      "  new ref create() => None\n"
      "primitive P\n"
      "  fun f[U: (Key #read & Boxed #read)]():\n"
      "    (Sub[U->Key ref] iso^ | T260[U->Key ref] val)\n"
      "  =>\n"
      "    Sub[U->Key ref]\n";

    TearDown();
    SetUp();
    TEST_COMPILE(with_undecided_u(chain.c_str()).c_str());
  }

  // 20-level union and intersection alias DAGs stay linear.
  {
    std::string u_dag =
      "class Key\n"
      "class Boxed\n"
      "trait Base[X]\n"
      "class S1[X] is Base[X]\n"
      "  new ref create() => None\n";

    for(int i = 2; i <= 43; i++)
      u_dag += "class S" + std::to_string(i) + "[X] is Base[X]\n";

    u_dag +=
      "type A0[X: Key #read] is (S1[X->Key ref] iso^ | S2[X->Key ref] trn^)\n"
      "type B0[X: Key #read] is (S1[X->Key ref] iso^ | S3[X->Key ref] trn^)\n";

    for(int k = 1; k <= 20; k++)
    {
      std::string prev_a = "A" + std::to_string(k - 1) + "[X]";
      std::string prev_b = "B" + std::to_string(k - 1) + "[X]";
      u_dag += "type A" + std::to_string(k) + "[X: Key #read] is (" +
        prev_a + " | " + prev_b + " | S" + std::to_string(2 * k + 2) +
        "[X->Key ref] trn^)\n";
      u_dag += "type B" + std::to_string(k) + "[X: Key #read] is (" +
        prev_a + " | " + prev_b + " | S" + std::to_string(2 * k + 3) +
        "[X->Key ref] trn^)\n";
    }

    u_dag +=
      "primitive P\n"
      "  fun f[U: (Key #read & Boxed #read)]():\n"
      "    (A20[U] | Base[U->Key ref] val)\n"
      "  =>\n"
      "    S1[U->Key ref]\n";

    TearDown();
    SetUp();
    TEST_COMPILE(with_undecided_u(u_dag.c_str()).c_str());

    std::string i_dag =
      "class Key\n"
      "class Boxed\n";

    for(int i = 1; i <= 43; i++)
      i_dag += "trait T" + std::to_string(i) + "[X]\n";

    i_dag += "trait SubI[X] is (T1[X]";

    for(int i = 2; i <= 43; i++)
      i_dag += " & T" + std::to_string(i) + "[X]";

    i_dag +=
      ")\n"
      "class Foo[X] is SubI[X]\n"
      "  new ref create() => None\n"
      "type IA0[X: Key #read] is (T1[X->Key ref] val & T2[X->Key ref] val)\n"
      "type IB0[X: Key #read] is (T1[X->Key ref] val & T3[X->Key ref] val)\n";

    for(int k = 1; k <= 20; k++)
    {
      std::string prev_a = "IA" + std::to_string(k - 1) + "[X]";
      std::string prev_b = "IB" + std::to_string(k - 1) + "[X]";
      i_dag += "type IA" + std::to_string(k) + "[X: Key #read] is (" +
        prev_a + " & " + prev_b + " & T" + std::to_string(2 * k + 2) +
        "[X->Key ref] val)\n";
      i_dag += "type IB" + std::to_string(k) + "[X: Key #read] is (" +
        prev_a + " & " + prev_b + " & T" + std::to_string(2 * k + 3) +
        "[X->Key ref] val)\n";
    }

    i_dag +=
      "primitive P\n"
      "  fun f[U: (Key #read & Boxed #read)]():\n"
      "    (SubI[U->Key ref] val & IA20[U])\n"
      "  =>\n"
      "    Foo[U->Key ref]\n";

    TearDown();
    SetUp();
    TEST_COMPILE(with_undecided_u(i_dag.c_str()).c_str());
  }
}

TEST_F(RecoverTest, CantAutoRecover_UndecidedViewpointInTypeArgument)
{
  const char* cases[] = {
    // Undecided origin erased via concrete provides typearg.
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "trait Base[X]\n"
    "class Evil[X] is Base[Impl val]\n"
    "class BaseImpl[X] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[A: (Impl #read & GrowTwo[U8] #read), B: (A & Impl #read)]():\n"
    "    (Evil[B->Impl ref] iso^ | Base[Impl val] val)\n"
    "  =>\n"
    "    BaseImpl[Impl val]\n",
    // Nothing relates Left or Right to Base, so the union stays.
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "trait Base[X]\n"
    "trait Left[X]\n"
    "trait Right[X]\n"
    "class Foo[X] is (Left[X] & Right[X] & Base[X])\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[T: (Impl #read & GrowTwo[U8] #read), U: (T & Impl #read)]():\n"
    "    ((Left[U->Impl ref] iso^ & Right[U->Impl ref] iso^) |\n"
    "      Base[U->Impl ref] val)\n"
    "  =>\n"
    "    Foo[U->Impl ref]\n",
    // Sub provides Base[Array[X]], and not Base[X].
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "trait Base[X]\n"
    "class Sub[X] is Base[Array[X]]\n"
    "class BaseImpl[X] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[T: (Impl #read & GrowTwo[U8] #read), U: (T & Impl #read)]():\n"
    "    (Sub[U->Impl ref] iso^ | Base[U->Impl ref] val)\n"
    "  =>\n"
    "    BaseImpl[U->Impl ref]\n"
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "function body isn't the result type");
  }

  const char* const others[] = {
    // Only Base has the undecided viewpoint.
    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "class Sub[X] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[Key val] iso^ | Base[U->Key box] val)\n"
    "  =>\n"
    "    Sub[Key val]\n",
    "class Key\n"
    "class Boxed\n"
    "interface Empty1[X]\n"
    "interface Empty2[X]\n"
    "class Good\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Empty1[U->Key ref] val | Empty2[U->Key ref] val)\n"
    "  =>\n"
    "    Good\n",
    "class Key\n"
    "class Boxed\n"
    "interface Empty1[X]\n"
    "interface Empty2[X]\n"
    "class Good\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Empty1[U->Key ref] val & Empty2[U->Key ref] val)\n"
    "  =>\n"
    "    Good\n",
    "class Key\n"
    "class Boxed\n"
    "interface BaseI[X]\n"
    "  fun f(x: X)\n"
    "interface SubI[X] is BaseI[X]\n"
    "class Impl[X] is SubI[X]\n"
    "  new ref create() => None\n"
    "  fun f(x: X) => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (SubI[U->Key ref] val | BaseI[U->Key ref] val)\n"
    "  =>\n"
    "    Impl[U->Key ref]\n",
    "class Key\n"
    "class Boxed\n"
    "interface BaseI[X]\n"
    "  fun f(x: X)\n"
    "interface SubI[X] is BaseI[X]\n"
    "class Impl[X] is SubI[X]\n"
    "  new ref create() => None\n"
    "  fun f(x: X) => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (SubI[U->Key ref] val & BaseI[U->Key ref] val)\n"
    "  =>\n"
    "    Impl[U->Key ref]\n",
    "class Key\n"
    "class Boxed\n"
    "interface BaseI[X]\n"
    "  fun f(x: X)\n"
    "class EvilStruct[X]\n"
    "  fun f(x: Key val) => None\n"
    "class BaseIImpl[X] is BaseI[X]\n"
    "  new ref create() => None\n"
    "  fun f(x: X) => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (EvilStruct[U->Key ref] iso^ | BaseI[U->Key ref] val)\n"
    "  =>\n"
    "    BaseIImpl[U->Key ref]\n",
    "class Key\n"
    "class Boxed\n"
    "trait BaseT[X]\n"
    "interface SubI[X] is BaseT[X]\n"
    "class Good[X] is BaseT[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (SubI[U->Key ref] iso^ | BaseT[U->Key ref] val)\n"
    "  =>\n"
    "    Good[U->Key ref]\n",
    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "class Sub[X] is Base[X]\n"
    "class BaseImpl[X] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] iso | Base[U->Key ref] iso^)\n"
    "  =>\n"
    "    BaseImpl[U->Key ref]\n",
    "class Key\n"
    "class Boxed\n"
    "class \\nosupertype\\ NoSup[X]\n"
    "interface Empty[X]\n"
    "class Good[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (NoSup[U->Key ref] iso^ | Empty[U->Key ref] val)\n"
    "  =>\n"
    "    Good[U->Key ref]\n",
    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "class Sub[X] is Base[X]\n"
    "class BaseImpl[X] is Base[X]\n"
    "  new box create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] iso^ | Base[U->Key ref] ref | Base[U->Key ref] val)\n"
    "  =>\n"
    "    BaseImpl[U->Key ref]\n",
    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "class Sub[X] is Base[X]\n"
    "class BaseImpl[X] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] iso^ | Base[U->Key box] val)\n"
    "  =>\n"
    "    BaseImpl[U->Key box]\n"
  };

  for(const char* src : others)
  {
    std::string undecided = with_undecided_u(src);
    SCOPED_TRACE(undecided);
    TearDown();
    SetUp();
    TEST_ERRORS_1(undecided.c_str(), "function body isn't the result type");
  }

  // ponyc can't tell whether one member is a subtype of the other. In the last
  // one, the value fits the first member as it is.
  const char* const unknown[] = {
    "class Key\n"
    "class Boxed\n"
    "interface Super[A: Any #any, X]\n"
    "  fun f(): Super[Array[A] val, X]\n"
    "interface Sub[A: Any #any, X] is Super[A, X]\n"
    "  fun f(): Sub[Array[A] val, X]\n"
    "class Impl[A: Any #any, X] is Sub[A, X]\n"
    "  new ref create() => None\n"
    "  fun f(): Sub[Array[A] val, X] => f()\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U8, U->Key ref] val | Super[U8, U->Key ref] val)\n"
    "  =>\n"
    "    Impl[U8, U->Key ref]\n",
    "class Key\n"
    "class Boxed\n"
    "interface Super[A: Any #any, X]\n"
    "  fun f(): Super[Array[A] val, X]\n"
    "interface Sub[A: Any #any, X] is Super[A, X]\n"
    "  fun f(): Sub[Array[A] val, X]\n"
    "class Impl[A: Any #any, X] is Sub[A, X]\n"
    "  new ref create() => None\n"
    "  fun f(): Sub[Array[A] val, X] => f()\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U8, U->Key ref] val & Super[U8, U->Key ref] val)\n"
    "  =>\n"
    "    Impl[U8, U->Key ref]\n",
    "class Key\n"
    "class Boxed\n"
    "interface BaseG[X]\n"
    "  fun f(): BaseG[Array[X]]\n"
    "class SubG[X]\n"
    "  new trn create() => None\n"
    "  fun f(): SubG[Array[X]] => f()\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (SubG[U->Key ref] trn^ | BaseG[U->Key ref] val)\n"
    "  =>\n"
    "    SubG[U->Key ref]\n"
  };

  for(const char* src : unknown)
  {
    std::string undecided = with_undecided_u(src);
    SCOPED_TRACE(undecided);
    TearDown();
    SetUp();
    TEST_ERRORS_1(undecided.c_str(),
      "can't determine whether this constructor call recovers: "
      "a check of its types stopped before it decided");
  }

  // Source code can't have these types: the type checker rejects invalid
  // intersections and unions with a struct or a bare type, and the others only
  // exist inside the compiler.
  {
    const char* api_src =
      "class Key\n"
      "class Boxed\n"
      "trait SuperI[X]\n"
      "trait SubI[X] is SuperI[X]\n"
      "class SubClass[X] is SuperI[X]\n"
      "struct StructType[X]\n"
      "interface Empty[X]\n"
      "primitive P\n"
      "  fun f[TRead: Key #read, C: #read, U: (Key #read & Boxed #read)](\n"
      "    sub_val: SubI[U->Key ref] val,\n"
      "    sub_iso_eph: SubI[U->Key ref] iso^,\n"
      "    super_box: SuperI[U->Key ref] box,\n"
      "    super_val: SuperI[U->Key ref] val,\n"
      "    sub_cls: SubClass[U->Key ref] val,\n"
      "    st: StructType[U->Key ref] iso^,\n"
      "    bare_fn: @{(U->Key ref)} val,\n"
      "    empty_val: Empty[U->Key ref] val,\n"
      "    tread_sub: TRead->SubClass[U->Key ref] ref,\n"
      "    c_param: C)\n"
      "  =>\n"
      "    None\n";
    TearDown();
    SetUp();
    TEST_COMPILE(api_src);

    ast_t* sub_val = type_of("sub_val");
    ast_t* sub_iso_eph = type_of("sub_iso_eph");
    ast_t* super_box = type_of("super_box");
    ast_t* super_val = type_of("super_val");
    ast_t* sub_cls = type_of("sub_cls");
    ast_t* st = type_of("st");
    ast_t* bare_fn = type_of("bare_fn");
    ast_t* empty_val = type_of("empty_val");
    ast_t* tread_sub = type_of("tread_sub");
    ast_t* c_param = type_of("c_param");
    ASSERT_NE((void*)NULL, sub_val);
    ASSERT_NE((void*)NULL, sub_iso_eph);
    ASSERT_NE((void*)NULL, super_box);
    ASSERT_NE((void*)NULL, super_val);
    ASSERT_NE((void*)NULL, sub_cls);
    ASSERT_NE((void*)NULL, st);
    ASSERT_NE((void*)NULL, bare_fn);
    ASSERT_NE((void*)NULL, empty_val);
    ASSERT_NE((void*)NULL, tread_sub);
    ASSERT_NE((void*)NULL, c_param);

    ast_t* upper_sub = viewpoint_upper(tread_sub, &opt);
    ASSERT_NE((void*)NULL, upper_sub);
    ASSERT_EQ(TK_NOMINAL, ast_id(upper_sub));
    ASSERT_TRUE(cap_series_ends_in_view(upper_sub));

    ast_t* sub_read = replace_cap_and_ephemeral(sub_cls, TK_CAP_READ, TK_NONE);
    ASSERT_NE((void*)NULL, sub_read);
    ASSERT_EQ(TK_NOMINAL, ast_id(sub_read));
    ASSERT_EQ(TK_CAP_READ, type_cap(sub_read));

    ast_t* c_constraint = ast_childidx((ast_t*)ast_data(c_param), 1);
    ASSERT_NE((void*)NULL, c_constraint);
    ASSERT_TRUE(is_bare_cap_set(c_constraint));
    ast_t* bare_val = replace_cap_and_ephemeral(c_constraint, TK_VAL, TK_NONE);
    ASSERT_NE((void*)NULL, bare_val);
    ASSERT_TRUE(is_bare_cap_set(bare_val));

    struct { const char* name; token_id kind; ast_t* a; ast_t* b; }
      bad_compounds[] = {
      { "isect_iso_eph_val", TK_ISECTTYPE, sub_iso_eph, super_val },
      { "isect_val_box", TK_ISECTTYPE, sub_val, super_box },
      { "isect_class_trait", TK_ISECTTYPE, sub_cls, super_val },
      { "union_struct_empty", TK_UNIONTYPE, st, empty_val },
      { "union_bare_empty", TK_UNIONTYPE, bare_fn, empty_val },
      { "union_bare_capset", TK_UNIONTYPE, sub_cls, bare_val },
    };

    for(const auto& item : bad_compounds)
    {
      SCOPED_TRACE(item.name);
      ast_t* comp = ast_from(item.a, item.kind);
      ast_append(comp, ast_dup(item.a));
      ast_append(comp, ast_dup(item.b));
      ast_t* res = newref_target_type(comp, NULL, &opt);
      EXPECT_EQ((void*)NULL, res);
      ast_free_unattached(res);
      ast_free_unattached(comp);
    }

    // Both types are subtypes of SuperI box, so the union collapses to it. A
    // constructor call isn't recovered to box.
    for(ast_t* sub : { upper_sub, sub_read })
    {
      ast_t* comp = ast_from(sub, TK_UNIONTYPE);
      ast_append(comp, ast_dup(sub));
      ast_append(comp, ast_dup(super_box));
      ast_t* res = newref_target_type(comp, NULL, &opt);
      ASSERT_NE((void*)NULL, res);
      EXPECT_EQ(TK_NOMINAL, ast_id(res));
      EXPECT_EQ(ast_data(super_box), ast_data(res));
      EXPECT_EQ(TK_BOX, type_cap(res));
      ast_free_unattached(res);
      ast_free_unattached(comp);
    }

    ast_free_unattached(bare_val);
    ast_free_unattached(upper_sub);
    ast_free_unattached(sub_read);
  }
}

TEST_F(RecoverTest, CantAutoRecover_ZeroInstantiationsVacuousTarget)
{
  const char* extra_cases[] = {
    // Undecided narrowed constraints (direct, transitive, conjunctive,
    // guarded-object-literal, and connected siblings) fall back to declared
    // capabilities.
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Undecided is (Impl val & GrowTwo[U8] val)\n"
    "class GNarrowUndec[T: Impl #read]\n"
    "  fun make(y: T->Foo ref): T->Foo ref =>\n"
    "    iftype T <: Undecided then Foo else y end\n",
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Undecided is (Impl val & GrowTwo[U8] val)\n"
    "class GDepNarrowUndec[A: Impl #read, B: A]\n"
    "  fun make(y: B->Foo ref): B->Foo ref =>\n"
    "    iftype A <: Undecided then Foo else y end\n",
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "trait Base\n"
    "  new create()\n"
    "class Impl is Base\n"
    "  new create() => None\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "class GJoinUndec[A: Base #read, B: (A & GrowTwo[U8] #read)]\n"
    "  fun make(y: B->Foo ref): B->Foo ref =>\n"
    "    iftype A <: Impl val then Foo else y end\n",
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Undecided is (Impl val & GrowTwo[U8] val)\n"
    "type AliasView[X: Impl #read] is X->Foo ref\n"
    "class GUndecSib[A: Impl #read, B: (A & Undecided)]\n"
    "  fun make(y: AliasView[A]): AliasView[A] =>\n"
    "    iftype A <: Impl val then Foo else y end\n",
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Undecided is (Impl val & GrowTwo[U8] val)\n"
    "class GNestedUndecSib[A: Impl #read, B: (A & Impl #read)]\n"
    "  fun make(y: A->Foo ref): A->Foo ref =>\n"
    "    iftype A <: Impl val then\n"
    "      iftype B <: Undecided then Foo else y end\n"
    "    else\n"
    "      y\n"
    "    end\n",
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Undecided is (Impl val & GrowTwo[U8] val)\n"
    "type AliasView[X: Impl #read] is X->Foo ref\n"
    "class GObjNarrowUndec[T: Impl #read]\n"
    "  fun make() => None\n"
    "  fun make() iftype T <: Undecided =>\n"
    "    object\n"
    "      fun f(y: AliasView[T]): AliasView[T] => Foo\n"
    "    end\n",
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Undecided is (Impl val & GrowTwo[U8] val)\n"
    "type AliasView[X: Impl #read] is X->Foo ref\n"
    "class GObjUndecSib[A: Impl #read, B: (A & Undecided)]\n"
    "  fun make() => None\n"
    "  fun make() iftype A <: Impl val =>\n"
    "    object\n"
    "      fun f(y: AliasView[A], z: (B | None)): AliasView[A] => Foo\n"
    "    end\n"
  };

  for(const char* src : extra_cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "function body isn't the result type");
  }

  {
    const char* src =
      "trait SuperI\n"
      "trait SubI is SuperI\n"
      "class Key\n"
      "class Foo is SubI\n"
      "  new ref create() => None\n"
      "type AliasView[X: Key #read] is X->Foo ref\n"
      "type ViewSubI[X: Key #read] is X->SubI ref\n"
      "class G[A: Key #any, B: (A & Key #read)]\n"
      "  fun f(v: AliasView[B], s: SubI val) =>\n"
      "    iftype B <: Key val then\n"
      "      iftype A <: Key iso then\n"
      "        let alias_ref: AliasView[B] = v\n"
      "        let mixed_isect: (ViewSubI[B] & SuperI val) = s\n"
      "        None\n"
      "      end\n"
      "    end\n";
    TearDown();
    SetUp();
    TEST_COMPILE(src);

    ast_t* alias_type = type_of("alias_ref");
    ASSERT_NE((void*)NULL, alias_type);
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(alias_type));
    ast_t* res = newref_target_type(alias_type, NULL, &opt);
    EXPECT_EQ((void*)NULL, res);
    ast_free_unattached(res);

    ast_t* isect_type = type_of("mixed_isect");
    ASSERT_NE((void*)NULL, isect_type);
    ASSERT_EQ(TK_ISECTTYPE, ast_id(isect_type));
    ast_t* res_isect = newref_target_type(isect_type, NULL, &opt);
    EXPECT_EQ((void*)NULL, res_isect);
    ast_free_unattached(res_isect);
  }

  // Direct API check: an object literal inside an unsatisfiable guarded
  // method gets synthesized type parameters without a narrowing origin;
  // newref_target_type must evaluate them under their declared constraints
  // and return NULL.
  {
    const char* src =
      "class Key\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "type AliasView[X: Key #read] is X->Foo ref\n"
      "class GObj[A: Key #any, B: (A & Key #read)]\n"
      "  fun make() => None\n"
      "  fun make() iftype B <: Key val and A <: Key iso =>\n"
      "    object\n"
      "      fun f(obj_alias: AliasView[B]) => None\n"
      "    end\n";
    TearDown();
    SetUp();
    TEST_COMPILE(src);

    ast_t* obj_alias = type_of("obj_alias");
    ASSERT_NE((void*)NULL, obj_alias);
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(obj_alias));
    ast_t* res = newref_target_type(obj_alias, NULL, &opt);
    EXPECT_EQ((void*)NULL, res);
    ast_free_unattached(res);
  }
}


TEST_F(RecoverTest, CanAutoRecover_ConstructableTypeParamCtor)
{
  const char* src =
    "class Boxed\n"
    "class Arg\n"
    "  new ref create() => None\n"
    "interface Make\n"
    "  new ref create()\n"
    "interface MakeTrn\n"
    "  new trn create()\n"
    "interface MakeBox\n"
    "  new box create()\n"
    "interface MakeArg\n"
    "  new ref create(x: Arg val)\n"
    "interface MakeTrnArg\n"
    "  new ref create(x: Arg trn)\n"
    "interface MakeGen\n"
    "  new ref make[X: Any #any]()\n"
    "class CMake is Make\n"
    "  new ref create() => None\n"
    "class CMakeTrn is MakeTrn\n"
    "  new trn create() => None\n"
    "class CMakeBox is MakeBox\n"
    "  new box create() => None\n"
    "class CMakeArg is MakeArg\n"
    "  new ref create(x: Arg val) => None\n"
    "class CMakeTrnArg is MakeTrnArg\n"
    "  new ref create(x: Arg trn) => None\n"
    "class CMakeGen is MakeGen\n"
    "  new ref make[X: Any #any]() => None\n"
    "class Foo\n"
    "  new create() => None\n"
    "type Id[X: Any #any] is X\n"
    "class Holder[A: Any #any]\n"
    "  var f: A\n"
    "  new create(init: A) => f = consume init\n"
    "primitive Example\n"
    "  fun to_iface[A: Make #read](): Make val =>\n"
    "    A.create()\n"
    "  fun to_explicit[A: Make #read](): A val =>\n"
    "    A.create()\n"
    "  fun to_fixed[A: Make val](): A =>\n"
    "    A.create()\n"
    "  fun to_narrowed[A: Make #read](fallback: A): A =>\n"
    "    iftype A <: Make val then A.create() else fallback end\n"
    "  fun nominal_to_narrowed[T: Any #read](y: T): T =>\n"
    "    iftype T <: Foo val then Foo else y end\n"
    "  fun arrow_tp_leaf[A: Boxed val, T: Foo val](): A->T =>\n"
    "    Foo\n"
    "  fun lift_iso[A: Make #read](): A iso^ =>\n"
    "    A.create()\n"
    "  fun lift_trn[A: Make #read](): A trn^ =>\n"
    "    A.create()\n"
    "  fun lift_trn_to_iso[A: MakeTrn #any](): A iso^ =>\n"
    "    A.create()\n"
    "  fun lift_trn_to_val[A: MakeTrn #any](): A val =>\n"
    "    A.create()\n"
    "  fun lift_box_to_val[A: MakeBox #any](): A val =>\n"
    "    A.create()\n"
    // Declared single-cap constraints whose constructor results canonicalize
    // to unmodified `A`, `A^`, or `A!`, including under an unsatisfiable
    // method specialization guard.
    "  fun canon_ref_val[A: Make ref](): A val =>\n"
    "    A.create()\n"
    "  fun canon_trn_iso[A: MakeTrn trn](): A iso^ =>\n"
    "    A.create()\n"
    "  fun canon_trn_val[A: MakeTrn trn](): A val =>\n"
    "    A.create()\n"
    "  fun canon_box_val[A: MakeBox trn](): A val =>\n"
    "    A.create()\n"
    "  fun canon_guard[A: Make ref](): Make val =>\n"
    "    A.create()\n"
    "  fun canon_guard[A: Make ref](): Make val iftype A <: Make val =>\n"
    "    A.create()\n"
    "  fun val_recv_plain[A: Make #read](a: A): A val =>\n"
    "    a.create()\n"
    "  fun val_recv_box[A: Make #read](a: A box): A iso^ =>\n"
    "    a.create()\n"
    "  fun val_recv_tag[A: Make #read](a: A tag): A trn^ =>\n"
    "    a.create()\n"
    "  fun box val_recv_this[A: Make #read](a: this->A): A val =>\n"
    "    a.create()\n"
    "  fun qualified_gen[A: MakeGen #read](): A iso^ =>\n"
    "    A.make[U8]()\n"
    "  fun safe_iso_arg[A: MakeArg #read](x: Arg val): A iso^ =>\n"
    "    A.create(x)\n"
    "  fun safe_trn_arg[A: MakeTrnArg #read](x: Arg trn): A val =>\n"
    "    A.create(consume x)\n"
    "  fun safe_trn_target_arg[A: MakeTrnArg #read](x: Arg trn): A trn^ =>\n"
    "    A.create(consume x)\n"
    "  fun def_param[A: Make val](x: A = A.create()): A =>\n"
    "    x\n"
    "  fun alias_target[A: Make val](): Id[A] =>\n"
    "    A.create()\n"
    "  fun iso_field_assign[A: Make val](h: Holder[A] iso, c: Bool) =>\n"
    "    h.f = A.create()\n"
    "    h.f = if c then A.create() else A.create() end\n"
    "  fun trn_field_assign[A: Make val](h: Holder[A] trn, c: Bool) =>\n"
    "    h.f = A.create()\n"
    "    h.f = if c then A.create() else A.create() end\n"
    "  fun non_return_union[A: Make #any](): None =>\n"
    "    let x: (A iso | A val) = A.create()\n"
    "    let arr: Array[(A iso | A val)] = [as (A iso | A val): A.create()]\n"
    "    _take_union[A](A.create())\n"
    "    None\n"
    "  fun _take_union[A: Make #any](x: (A iso | A val)) => None\n"
    "  fun uniform_view[A: Make #read, B: Boxed val](): B->A ref =>\n"
    "    A.create()\n"
    "  fun uniform_view_clears_eph[A: Make #read, B: Boxed val]():\n"
    "    B->A iso^\n"
    "  =>\n"
    "    A.create()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Example.to_iface[CMake ref]()\n"
    "    Example.to_explicit[CMake ref]()\n"
    "    Example.to_fixed[CMake val]()\n"
    "    Example.to_narrowed[CMake val](recover CMake end)\n"
    "    Example.nominal_to_narrowed[Foo val](recover Foo end)\n"
    "    Example.arrow_tp_leaf[Boxed val, Foo val]()\n"
    "    Example.lift_iso[CMake ref]()\n"
    "    Example.lift_trn[CMake ref]()\n"
    "    Example.lift_trn_to_iso[CMakeTrn trn]()\n"
    "    Example.lift_trn_to_val[CMakeTrn trn]()\n"
    "    Example.lift_box_to_val[CMakeBox box]()\n"
    "    Example.canon_ref_val[CMake ref]()\n"
    "    Example.canon_trn_iso[CMakeTrn trn]()\n"
    "    Example.canon_trn_val[CMakeTrn trn]()\n"
    "    Example.canon_box_val[CMakeBox trn]()\n"
    "    Example.canon_guard[CMake ref]()\n"
    "    Example.val_recv_plain[CMake ref](CMake)\n"
    "    Example.val_recv_box[CMake ref](CMake)\n"
    "    Example.val_recv_tag[CMake ref](CMake)\n"
    "    Example.val_recv_this[CMake ref](CMake)\n"
    "    Example.qualified_gen[CMakeGen ref]()\n"
    "    Example.safe_iso_arg[CMakeArg ref](recover Arg end)\n"
    "    Example.safe_trn_arg[CMakeTrnArg ref](recover Arg end)\n"
    "    Example.safe_trn_target_arg[CMakeTrnArg ref](recover Arg end)\n"
    "    Example.def_param[CMake val]()\n"
    "    Example.alias_target[CMake val]()\n"
    "    Example.iso_field_assign[CMake val](\n"
    "      recover Holder[CMake val](recover CMake end) end, true)\n"
    "    Example.trn_field_assign[CMake val](\n"
    "      recover trn Holder[CMake val](recover CMake end) end, true)\n"
    "    Example.non_return_union[CMake ref]()\n"
    "    Example.uniform_view[CMake ref, Boxed val]()\n"
    "    Example.uniform_view_clears_eph[CMake ref, Boxed val]()\n";

  TEST_COMPILE_IR(src);

  // Direct API test for flattened union leaves of constructable type-parameter
  // constructor calls, including non-lifting B: MakeIso #any*.
  {
    const char* api_src =
      "interface MakeRef\n"
      "  new ref create()\n"
      "interface MakeIso\n"
      "  new iso create()\n"
      "class G[A: MakeRef #any, B: MakeIso #any*]\n"
      "  fun f(u_ref_val: (A ref | A val),\n"
      "    u_ref_iso: (A ref | A iso^),\n"
      "    u_iso_trn: (A iso^ | A trn^),\n"
      "    u_ref_tag: (A ref | A tag),\n"
      "    u_canon_ref: (B | B ref),\n"
      "    t_iso: A iso^, t_trn: A trn^, t_val: A val,\n"
      "    b_iso: B iso^, b_val: B val)\n"
      "  =>\n"
      "    let c_a = A.create()\n"
      "    let c_b = B.create()\n"
      "    None\n";
    TearDown();
    SetUp();
    TEST_COMPILE(api_src);

    ast_t* c_a = lookup_type("G");
    ASSERT_NE((void*)NULL, c_a);
    ast_t* call_a = NULL;
    ast_t* call_b = NULL;
    ast_t* g_f = lookup_in(c_a, "f");
    ASSERT_NE((void*)NULL, g_f);
    ast_t* body = ast_childidx(g_f, 7);

    for(ast_t* s = ast_child(body); s != NULL; s = ast_sibling(s))
    {
      if(ast_id(s) != TK_ASSIGN)
        continue;

      ast_t* lhs = ast_child(s);
      ast_t* rhs = ast_childidx(s, 1);

      if(ast_id(lhs) == TK_LET)
      {
        const char* name = ast_name(ast_child(lhs));

        if(strcmp(name, "c_a") == 0)
          call_a = rhs;
        else if(strcmp(name, "c_b") == 0)
          call_b = rhs;
      }
    }

    ASSERT_NE((void*)NULL, call_a);
    ASSERT_NE((void*)NULL, call_b);

    ast_t* t_iso = type_of("t_iso");
    ast_t* t_trn = type_of("t_trn");
    ast_t* t_val = type_of("t_val");
    ast_t* b_iso = type_of("b_iso");
    ast_t* b_val = type_of("b_val");
    ast_t* orig_a = ast_dup(ast_type(call_a));
    ast_t* orig_b = ast_dup(ast_type(call_b));

    ast_settype(call_a, ast_dup(type_of("u_ref_val")));
    ast_t* r = recovered_newref_type(t_val, call_a, NULL, &opt);
    ASSERT_NE((void*)NULL, r);
    EXPECT_EQ(TK_VAL, type_cap(r));
    ast_free_unattached(r);
    EXPECT_EQ((void*)NULL, recovered_newref_type(t_iso, call_a, NULL, &opt));
    EXPECT_EQ((void*)NULL, recovered_newref_type(t_trn, call_a, NULL, &opt));

    ast_settype(call_a, ast_dup(type_of("u_ref_iso")));
    r = recovered_newref_type(t_iso, call_a, NULL, &opt);
    ASSERT_NE((void*)NULL, r);
    EXPECT_EQ(TK_ISO, type_cap(r));
    EXPECT_EQ(TK_EPHEMERAL, type_eph(r));
    ast_free_unattached(r);
    r = recovered_newref_type(t_trn, call_a, NULL, &opt);
    ASSERT_NE((void*)NULL, r);
    EXPECT_EQ(TK_TRN, type_cap(r));
    EXPECT_EQ(TK_EPHEMERAL, type_eph(r));
    ast_free_unattached(r);
    r = recovered_newref_type(t_val, call_a, NULL, &opt);
    ASSERT_NE((void*)NULL, r);
    EXPECT_EQ(TK_VAL, type_cap(r));
    ast_free_unattached(r);

    ast_settype(call_a, ast_dup(type_of("u_iso_trn")));
    r = recovered_newref_type(t_iso, call_a, NULL, &opt);
    ASSERT_NE((void*)NULL, r);
    EXPECT_EQ(TK_ISO, type_cap(r));
    ast_free_unattached(r);
    r = recovered_newref_type(t_val, call_a, NULL, &opt);
    ASSERT_NE((void*)NULL, r);
    EXPECT_EQ(TK_VAL, type_cap(r));
    ast_free_unattached(r);
    EXPECT_EQ((void*)NULL, recovered_newref_type(t_trn, call_a, NULL, &opt));

    ast_settype(call_a, ast_dup(type_of("u_ref_tag")));
    EXPECT_EQ((void*)NULL, recovered_newref_type(t_iso, call_a, NULL, &opt));
    EXPECT_EQ((void*)NULL, recovered_newref_type(t_trn, call_a, NULL, &opt));
    EXPECT_EQ((void*)NULL, recovered_newref_type(t_val, call_a, NULL, &opt));
    ast_settype(call_a, orig_a);

    // Plain B has #any*, not iso^, so (B | B ref) cannot lift.
    // Also B.create() (new iso create()) never lifts.
    EXPECT_EQ((void*)NULL, recovered_newref_type(b_iso, call_b, NULL, &opt));
    EXPECT_EQ((void*)NULL, recovered_newref_type(b_val, call_b, NULL, &opt));
    ast_settype(call_b, ast_dup(type_of("u_canon_ref")));
    EXPECT_EQ((void*)NULL, recovered_newref_type(b_iso, call_b, NULL, &opt));
    ast_settype(call_b, orig_b);
  }

  {
    const char* canon_src =
      "interface Make\n"
      "  new ref create()\n"
      "interface MakeTrn\n"
      "  new trn create()\n"
      "interface MakeBox\n"
      "  new box create()\n"
      "interface MakeIso\n"
      "  new iso create()\n"
      "type Aliased[X: Any #any*] is X!\n"
      "class G[T: Make val, B: MakeIso #any*, M: MakeTrn #any,\n"
      "  R: Make ref, K: MakeTrn trn, X: MakeBox trn]\n"
      "  fun f(t_ref: T ref, t_box: T box, t_tag: T tag,\n"
      "    t_iso_bang: T iso!, t_trn_bang: T trn!,\n"
      "    b_iso_t: B iso, m_trn_t: M trn,\n"
      "    r_val: R val, k_iso: K iso, x_val: X val)\n"
      "  =>\n"
      "    let c_m = M.create()\n"
      "    let c_r = R.create()\n"
      "    let c_k = K.create()\n"
      "    let c_x = X.create()\n"
      "    iftype B <: MakeIso iso^ then\n"
      "      let u_b: (B | B ref) = B.create()\n"
      "      let u_b_series: (Aliased[B]^ | B ref) = B.create()\n"
      "      let u_b_tag: (B | B tag) = B.create()\n"
      "      let c_b = B.create()\n"
      "      None\n"
      "    end\n";
    TearDown();
    SetUp();
    TEST_COMPILE(canon_src);

    // Explicit non-lifting caps on T: Make val must return NULL (never fall
    // through to T's declared Make val constraint).
    EXPECT_EQ((void*)NULL, newref_target_type(type_of("t_ref"), NULL, &opt));
    EXPECT_EQ((void*)NULL, newref_target_type(type_of("t_box"), NULL, &opt));
    EXPECT_EQ((void*)NULL, newref_target_type(type_of("t_tag"), NULL, &opt));
    EXPECT_EQ((void*)NULL,
      newref_target_type(type_of("t_iso_bang"), NULL, &opt));
    EXPECT_EQ((void*)NULL,
      newref_target_type(type_of("t_trn_bang"), NULL, &opt));

    ast_t* u_b = type_of("u_b");
    ast_t* u_b_series = type_of("u_b_series");
    ast_t* u_b_tag = type_of("u_b_tag");
    ast_t* b_iso_t = type_of("b_iso_t");
    ast_t* m_trn_t = type_of("m_trn_t");
    ast_t* r_val = type_of("r_val");
    ast_t* k_iso = type_of("k_iso");
    ast_t* x_val = type_of("x_val");
    ASSERT_NE((void*)NULL, u_b);
    ASSERT_NE((void*)NULL, u_b_series);
    ASSERT_NE((void*)NULL, u_b_tag);
    ASSERT_NE((void*)NULL, b_iso_t);
    ASSERT_NE((void*)NULL, m_trn_t);
    ASSERT_NE((void*)NULL, r_val);
    ASSERT_NE((void*)NULL, k_iso);
    ASSERT_NE((void*)NULL, x_val);
    ast_t* g = lookup_type("G");
    ast_t* gf = lookup_in(g, "f");
    ast_t* body = ast_childidx(gf, 7);
    ast_t* call_m = ast_childidx(ast_child(body), 1);
    ast_t* stmt_r = ast_sibling(ast_child(body));
    ast_t* stmt_k = ast_sibling(stmt_r);
    ast_t* stmt_x = ast_sibling(stmt_k);
    ast_t* call_r = ast_childidx(stmt_r, 1);
    ast_t* call_k = ast_childidx(stmt_k, 1);
    ast_t* call_x = ast_childidx(stmt_x, 1);
    ASSERT_NE((void*)NULL, call_m);
    ASSERT_NE((void*)NULL, call_r);
    ASSERT_NE((void*)NULL, call_k);
    ASSERT_NE((void*)NULL, call_x);
    // Verify R.create(), K.create(), and X.create() actually canonicalized
    // without a constructor conversion entry.
    EXPECT_FALSE(cap_series_has_conversion(ast_type(call_r)));
    EXPECT_FALSE(cap_series_has_conversion(ast_type(call_k)));
    EXPECT_FALSE(cap_series_has_conversion(ast_type(call_x)));
    EXPECT_EQ(TK_EPHEMERAL, type_eph(ast_type(call_k)));
    EXPECT_EQ(TK_ALIASED, type_eph(ast_type(call_x)));
    ast_t* r_rec = recovered_newref_type(r_val, call_r, NULL, &opt);
    ASSERT_NE((void*)NULL, r_rec);
    ast_free_unattached(r_rec);
    ast_t* k_rec = recovered_newref_type(k_iso, call_k, NULL, &opt);
    ASSERT_NE((void*)NULL, k_rec);
    ast_free_unattached(k_rec);
    ast_t* x_rec = recovered_newref_type(x_val, call_x, NULL, &opt);
    ASSERT_NE((void*)NULL, x_rec);
    ast_free_unattached(x_rec);
    // trn constructor does not lift to trn.
    EXPECT_EQ((void*)NULL, recovered_newref_type(m_trn_t, call_m, NULL, &opt));

    // Positive non-empty cap_series replay for both target resolution and
    // union constructor leaf capability replay (`Aliased[B]^` on iso^ -> iso^).
    ast_t* b_series_target = ast_child(u_b_series);
    ASSERT_NE((void*)NULL, b_series_target);
    ast_t* series_unfolded = typealias_unfold(b_series_target);
    ASSERT_NE((void*)NULL, series_unfolded);
    EXPECT_FALSE(cap_series_empty(series_unfolded));
    ast_t* series_res = newref_target_type(series_unfolded, NULL, &opt);
    ASSERT_NE((void*)NULL, series_res);
    EXPECT_EQ(TK_ISO, type_cap(series_res));
    ast_free_unattached(series_res);
    ast_free_unattached(series_unfolded);

    ast_t* iftype_set = ast_sibling(stmt_x);
    ast_t* then_body = ast_childidx(ast_child(iftype_set), 2);
    ast_t* call_b = NULL;

    for(ast_t* s = ast_child(then_body); s != NULL; s = ast_sibling(s))
    {
      if((ast_id(s) == TK_ASSIGN) && (ast_id(ast_child(s)) == TK_LET) &&
        (strcmp(ast_name(ast_child(ast_child(s))), "c_b") == 0))
        call_b = ast_childidx(s, 1);
    }

    ASSERT_NE((void*)NULL, call_b);
    ast_t* orig_b = ast_dup(ast_type(call_b));
    ast_settype(call_b, ast_dup(u_b));
    ast_t* r = recovered_newref_type(b_iso_t, call_b, NULL, &opt);
    ASSERT_NE((void*)NULL, r);
    ast_free_unattached(r);

    ast_t* u_b_series_unfolded = ast_dup(u_b_series);
    ast_t* first_mem = ast_child(u_b_series_unfolded);
    ast_t* unfolded_mem = typealias_unfold(first_mem);
    ASSERT_NE((void*)NULL, unfolded_mem);
    EXPECT_FALSE(cap_series_empty(unfolded_mem));
    ast_replace(&first_mem, unfolded_mem);
    ast_settype(call_b, u_b_series_unfolded);
    r = recovered_newref_type(b_iso_t, call_b, NULL, &opt);
    ASSERT_NE((void*)NULL, r);
    ast_free_unattached(r);

    // Explicit B tag member must not be mistaken for B's narrowed iso^ capset.
    ast_settype(call_b, ast_dup(u_b_tag));
    EXPECT_EQ((void*)NULL, recovered_newref_type(b_iso_t, call_b, NULL, &opt));
    ast_settype(call_b, orig_b);
  }

  // Suggests an explicit recover for a constructable type-parameter
  // constructor on an uncombinable union receiver.
  {
    const char* note_src =
      "interface Make\n"
      "  new ref create()\n"
      "class TakeVal[A: Make #any]\n"
      "  fun f(x: A val) => None\n"
      "class TakeRef[A: Make #any]\n"
      "  fun f(x: A ref) => None\n"
      "primitive P\n"
      "  fun call[A: Make #any](r: (TakeVal[A] | TakeRef[A])) =>\n"
      "    r.f(A.create())\n";
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(note_src, "ir",
      "argument not assignable to parameter",
      "Perhaps you meant to put it in a 'recover' expression"));
  }
}


TEST_F(RecoverTest, CanAutoRecover_SingleCapTypeParamTargets)
{
  const char* src =
    "class Other\n"
    "class Arg\n"
    "  new ref create() => None\n"
    "interface Make\n"
    "  new ref create()\n"
    "interface MakeArg\n"
    "  new ref create(x: Arg val)\n"
    "class CMake is Make\n"
    "  new ref create() => None\n"
    "class CMakeArg is MakeArg\n"
    "  new ref create(x: Arg val) => None\n"
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  new ref create() => None\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Cell\n"
    "trait BoxCell[X]\n"
    "  new ref create()\n"
    "class CVal is BoxCell[Cell val]\n"
    "  new ref create() => None\n"
    "class CRef is BoxCell[Cell ref]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    // Constructor call recovers from a declared single-cap constraint even
    // inside an unsatisfiable iftype branch (with safe arg).
    "  fun decl_unsat[T: MakeArg val](x: Arg val, fallback: T): T =>\n"
    "    iftype T <: MakeArg ref then T.create(x) else fallback end\n"
    "  fun decl_iso[T: Make iso](): T^ =>\n"
    "    T.create()\n"
    "  fun decl_trn[T: Make trn](): T^ =>\n"
    "    T.create()\n"
    "  fun narrowed_trn[T: Make #any](): T^ ? =>\n"
    "    iftype T <: Make trn then T.create() else error end\n"
    "  fun array_two_elem[T: Make val](): Array[T] =>\n"
    "    [as T: T.create(); T.create()]\n"
    // Indeterminate declared constraint resolved to val by active narrowing
    // in both expression and return positions.
    "  fun decl_indet_narrowed_yes[\n"
    "    A: ((Impl ref & GrowTwo[U8] ref) | CMake val)](fallback: A): A\n"
    "  =>\n"
    "    iftype A <: CMake val then CMake else fallback end\n"
    "  fun decl_indet_narrowed_yes_return[\n"
    "    A: ((Impl ref & GrowTwo[U8] ref) | CMake val)](fallback: A): A\n"
    "  =>\n"
    "    iftype A <: CMake val then\n"
    "      return CMake\n"
    "    end\n"
    "    fallback\n"
    "  fun unnarrowed_corr[A: (CMake val | Other ref),\n"
    "    B: (A & CMake #read)](): B\n"
    "  =>\n"
    "    B.create()\n"
    "  fun fwd_narrow_iftype[A: Make #read, B: A](fb: B): B =>\n"
    "    iftype A <: Make val then B.create() else fb end\n"
    "  fun fwd_narrow_guard[A: Make #read, B: A](fb: B): B =>\n"
    "    fb\n"
    "  fun fwd_narrow_guard[A: Make #read, B: A](fb: B): B\n"
    "    iftype A <: Make val\n"
    "  =>\n"
    "    B.create()\n"
    // Modifier replay on narrowed single-cap target: B! on iso^ -> iso, and
    // T^ on #any* narrowed to iso -> iso^.
    "  fun narrowed_bang_iso_eph[A: Any #any*, B: (A & Make #any*)](\n"
    "    fb: B!): B!\n"
    "  =>\n"
    "    iftype A <: (CMake iso^ | Other ref) then\n"
    "      iftype B <: CMake #any* then B.create() else fb end\n"
    "    else\n"
    "      fb\n"
    "    end\n"
    "  fun star_hat_narrowed_iso[T: Make #any*](): T^ ? =>\n"
    "    iftype T <: Make iso then T.create() else error end\n"
    // #any* narrowed to iso (both iso^ and iso share base cap iso).
    "  fun star_narrowed_iso[T: Make #any*](): T ? =>\n"
    "    iftype T <: Make iso then T.create() else error end\n"
    // Tuple-capable single-cap type parameter (Any val can be (U8, U8)).
    "  fun tuple_single_cap[T: Any val](fb: T): T =>\n"
    "    iftype T <: CMake val then CMake else fb end\n"
    // Consistent declared-constraint recovery across declared-type positions
    // inside an unsatisfiable narrowed branch.
    "  fun _take_t[T: Any #any](x: T) => None\n"
    "  fun decl_unsat_fallback[T: Make val](c: Bool, fb: T) =>\n"
    "    iftype T <: Make ref then\n"
    "      let x: T = T.create()\n"
    "      _take_t[T](T.create())\n"
    "      let y: T = if c then T.create() else fb end\n"
    "      let arr: Array[T] = [as T: T.create()]\n"
    "      None\n"
    "    end\n"
    // Explicit non-lifting cap on indeterminate T does not trigger
    // indeterminate error, and untyped inferred locals do not either.
    "  fun indet_explicit_box[T: Impl #read]() =>\n"
    "    iftype T <: (Impl val & GrowTwo[U8] val) then\n"
    "      let x: T box = Impl\n"
    "      None\n"
    "    end\n"
    "  fun indet_untyped_local[A: (Impl #read & GrowTwo[U8] #read)](\n"
    "    c: Bool, a: A)\n"
    "  =>\n"
    "    iftype A <: Impl ref then\n"
    "      let x = if c then a else A.create() end\n"
    "      let y = A.create()\n"
    "      None\n"
    "    end\n"
    // Top-level non-iftype control-flow bound arguments on partial
    // applications are excluded from constructor recovery, so they do not
    // fail with an indeterminate target error.
    "class GuardPartial[A: (Impl #read & GrowTwo[U8] #read)]\n"
    "  fun take(x: A) => None\n"
    "  fun f(c: Bool, a: A) => None\n"
    "  fun f(c: Bool, a: A) iftype A <: Impl ref =>\n"
    "    this~take(if c then Impl else a end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.decl_unsat[CMakeArg val](recover Arg end,\n"
    "      recover CMakeArg(recover Arg end) end)\n"
    "    P.decl_iso[CMake iso]()\n"
    "    P.decl_trn[CMake trn]()\n"
    "    try P.narrowed_trn[CMake trn]()? end\n"
    "    P.array_two_elem[CMake val]()\n"
    "    P.decl_indet_narrowed_yes[CMake val](recover CMake end)\n"
    "    P.decl_indet_narrowed_yes_return[CMake val](recover CMake end)\n"
    "    P.unnarrowed_corr[CMake val, CMake val]()\n"
    "    P.fwd_narrow_iftype[CMake val, CMake val](recover CMake end)\n"
    "    P.fwd_narrow_guard[CMake val, CMake val](recover CMake end)\n"
    "    P.narrowed_bang_iso_eph[CMake iso^, CMake iso^](recover CMake end)\n"
    "    try P.star_hat_narrowed_iso[CMake iso]()? end\n"
    "    try P.star_narrowed_iso[CMake iso]()? end\n"
    "    P.tuple_single_cap[CMake val](recover CMake end)\n"
    "    P.decl_unsat_fallback[CMake val](true, recover CMake end)\n";

  TEST_COMPILE_IR(src);

  // Subtype checking compares these targets against their syntactic `#read`
  // cap, so verify target resolution and recovery directly.
  {
    const char* this_src =
      "class Other\n"
      "interface Make\n"
      "  new ref create()\n"
      "class CMake is Make\n"
      "  new ref create() => None\n"
      "class Cell\n"
      "trait BoxCell[X]\n"
      "  new ref create()\n"
      "class CVal is BoxCell[Cell val]\n"
      "  new ref create() => None\n"
      "class CRef is BoxCell[Cell ref]\n"
      "  new ref create() => None\n"
      "class CIso is BoxCell[Cell iso]\n"
      "  new ref create() => None\n"
      "trait HasOut[X]\n"
      "trait HasIn[Y]\n"
      "class PairVal is (HasOut[Cell val] & HasIn[Cell val])\n"
      "  new ref create() => None\n"
      "class PairMixed is (HasOut[Cell val] & HasIn[Cell box])\n"
      "  new ref create() => None\n"
      "primitive P\n"
      "  fun narrowed_corr[A: (CMake val | Other ref),\n"
      "    B: (A & Make #any)](b: B)\n"
      "  =>\n"
      "    iftype B <: CMake #read then\n"
      "      let b_narrowed: B = b\n"
      "      let c_b = B.create()\n"
      "      None\n"
      "    end\n"
      "  fun box prim_direct[\n"
      "    A: (BoxCell[this->Cell ref] #read & (CIso ref | CVal val))](\n"
      "    p_direct: A)\n"
      "  =>\n"
      "    None\n"
      "  fun box prim_narrowed[A: BoxCell[this->Cell ref] #read](a: A) =>\n"
      "    iftype A <: (CIso ref | CVal val) then\n"
      "      let p_narrowed: A = a\n"
      "      None\n"
      "    end\n"
      "  fun box prim_trans[A: BoxCell[this->Cell ref] #read,\n"
      "    B: (A & (CIso ref | CVal val))](p_trans: B)\n"
      "  =>\n"
      "    None\n"
      "  fun box narrowed_ctor[A: BoxCell[this->Cell ref] #read](fb: A): A =>\n"
      "    iftype A <: CRef val then A.create() else fb end\n"
      "  fun box two_enclosing[X: HasOut[this->Cell ref] #read]() =>\n"
      "    object\n"
      "      fun box mid[Y: HasIn[this->Cell ref] #read]() =>\n"
      "        object\n"
      "          fun inner[\n"
      "            A: (X & Y & (PairVal val | PairMixed ref))](p_two: A)\n"
      "          =>\n"
      "            None\n"
      "        end\n"
      "    end\n"
      "  fun tuple_only[T: Any val](t_any_val: T) => None\n"
      "class C\n"
      "  fun box cls_direct[\n"
      "    A: (BoxCell[this->Cell ref] #read & (CRef ref | CVal val))](\n"
      "    c_direct: A)\n"
      "  =>\n"
      "    None\n"
      "  fun box cls_trans[A: BoxCell[this->Cell ref] #read,\n"
      "    B: (A & (CRef ref | CVal val))](c_trans: B)\n"
      "  =>\n"
      "    None\n";
    TearDown();
    SetUp();
    TEST_COMPILE(this_src);

    ast_t* prim = lookup_type("P");
    ASSERT_NE((void*)NULL, prim);

    // Un-narrowed tuple-capable T: Any val resolves from its declared cap.
    ast_t* rt = newref_target_type(type_of("t_any_val"), NULL, &opt);
    ASSERT_NE((void*)NULL, rt);
    EXPECT_EQ(TK_VAL, type_cap(rt));
    ast_free_unattached(rt);

    // The two enclosing `this` vary independently. If both are val, A can be a
    // PairVal val. If the outer one is val and the other is box, it can be a
    // PairMixed ref.
    EXPECT_EQ((void*)NULL,
      newref_target_type(type_of("p_two"), NULL, &opt));

    // Narrowed correlated disjoint constraint: B resolves to val and
    // B.create() recovers to B val.
    ast_t* b_narrowed = type_of("b_narrowed");
    ASSERT_NE((void*)NULL, b_narrowed);
    ast_t* rn = newref_target_type(b_narrowed, NULL, &opt);
    ASSERT_NE((void*)NULL, rn);
    EXPECT_EQ(TK_VAL, type_cap(rn));
    ast_free_unattached(rn);

    ast_t* nc_fun = lookup_in(prim, "narrowed_corr");
    ASSERT_NE((void*)NULL, nc_fun);
    ast_t* nc_iftype = ast_child(ast_childidx(nc_fun, 7));
    ast_t* nc_then = ast_childidx(ast_child(nc_iftype), 2);
    ast_t* call_b = NULL;

    for(ast_t* s = ast_child(nc_then); s != NULL; s = ast_sibling(s))
    {
      if((ast_id(s) == TK_ASSIGN) && (ast_id(ast_child(s)) == TK_LET) &&
        (strcmp(ast_name(ast_child(ast_child(s))), "c_b") == 0))
        call_b = ast_childidx(s, 1);
    }

    ASSERT_NE((void*)NULL, call_b);
    ast_t* rec_b = recovered_newref_type(b_narrowed, call_b, NULL, &opt);
    ASSERT_NE((void*)NULL, rec_b);
    EXPECT_EQ(TK_TYPEPARAMREF, ast_id(rec_b));
    EXPECT_EQ(TK_VAL, type_cap(rec_b));
    ast_free_unattached(rec_b);

    // No capability of `this` makes this->Cell ref a Cell iso, so A can't be a
    // CIso.
    ast_t* r1 = newref_target_type(type_of("p_direct"), NULL, &opt);
    ASSERT_NE((void*)NULL, r1);
    EXPECT_EQ(TK_VAL, type_cap(r1));
    ast_free_unattached(r1);

    ast_t* r2 = newref_target_type(type_of("p_narrowed"), NULL, &opt);
    ASSERT_NE((void*)NULL, r2);
    EXPECT_EQ(TK_VAL, type_cap(r2));
    ast_free_unattached(r2);

    ast_t* r3 = newref_target_type(type_of("p_trans"), NULL, &opt);
    ASSERT_NE((void*)NULL, r3);
    EXPECT_EQ(TK_VAL, type_cap(r3));
    ast_free_unattached(r3);

    // A can be a CRef ref if `this` is ref, and a CVal val if it's val.
    EXPECT_EQ((void*)NULL,
      newref_target_type(type_of("c_direct"), NULL, &opt));
    EXPECT_EQ((void*)NULL,
      newref_target_type(type_of("c_trans"), NULL, &opt));
  }
}


TEST_F(RecoverTest, CantAutoRecover_ConstructableTypeParamCtorAndTargets)
{
  const char* cases[] = {
    // Explicit non-lifting cap must not fall through to declared or narrowed
    // single-cap target resolution, and box constructors cannot lift to iso
    // or trn.
    "interface MakeBox\n"
    "  new box create()\n"
    "primitive P\n"
    "  fun f[T: MakeBox val](): T ref => T.create()\n",
    "interface MakeBox\n"
    "  new box create()\n"
    "primitive P\n"
    "  fun f[A: MakeBox #any](): A iso^ => A.create()\n",
    "interface MakeBox\n"
    "  new box create()\n"
    "primitive P\n"
    "  fun f[A: MakeBox #any](): A trn^ => A.create()\n",
    // Non-lifting constructor capabilities.
    "interface MakeVal\n"
    "  new val create()\n"
    "primitive P\n"
    "  fun f[A: MakeVal #any](): A iso^ => A.create()\n",
    "interface MakeTag\n"
    "  new tag create()\n"
    "primitive P\n"
    "  fun f[A: MakeTag #any](): A val => A.create()\n",
    "actor Act\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f(): Act val => Act\n",
    "actor Act\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f[A: Act #any](): A val => A.create()\n",
    // Unsafe constructor arguments.
    "class Arg\n"
    "  new ref create() => None\n"
    "interface MakeArg\n"
    "  new ref create(x: Arg ref)\n"
    "primitive P\n"
    "  fun f[A: MakeArg #read](x: Arg ref): A val => A.create(x)\n",
    "class Arg\n"
    "  new ref create() => None\n"
    "interface MakeTrnArg\n"
    "  new ref create(x: Arg trn)\n"
    "primitive P\n"
    "  fun f[A: MakeTrnArg #read](x: Arg trn): A iso^ =>\n"
    "    A.create(consume x)\n",
    "class Arg\n"
    "  new ref create() => None\n"
    "interface MakeBoxArg\n"
    "  new ref create(x: Arg box)\n"
    "primitive P\n"
    "  fun f[A: MakeBoxArg #read](x: Arg box): A trn^ =>\n"
    "    A.create(x)\n",
    // Modifier replay rejections (multi-cap after !, including viewed
    // ref->T! on #send* and T! on (Make iso | Make iso^)).
    "interface Make\n"
    "  new ref create()\n"
    "primitive P\n"
    "  fun f[T: Make #any*](fb: T!): T! =>\n"
    "    iftype T <: (Make iso^ | Make val) then T.create() else fb end\n",
    "interface Make\n"
    "  new ref create()\n"
    "primitive P\n"
    "  fun f[T: Make #any*](fb: T!): T! =>\n"
    "    iftype T <: (Make iso | Make iso^) then T.create() else fb end\n",
    "interface Make\n"
    "  new ref create()\n"
    "class Key\n"
    "primitive P\n"
    "  fun f[K: Key ref, T: Make #send*](fb: K->T!): K->T! =>\n"
    "    iftype T <: (Make iso | Make iso^) then T.create() else fb end\n",
    "class Other\n"
    "interface Make\n"
    "  new ref create()\n"
    "primitive P\n"
    "  fun f[A: (Make #any* | Other ref), B: (A & Make #any*)](fb: B!): B! =>\n"
    "    iftype A <: (Make iso^ | Make val) then\n"
    "      iftype B <: Make #any* then B.create() else fb end\n"
    "    else\n"
    "      fb\n"
    "    end\n",
    // Multi-cap and tuple-capable multi-cap targets.
    "interface Make\n"
    "  new ref create()\n"
    "primitive P\n"
    "  fun f[T: Make #read](): T => T.create()\n",
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[T: Any #read](fb: T): T =>\n"
    "    iftype T <: Foo #read then Foo else fb end\n",
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f(): (Foo val | (Foo val, Foo ref)) => Foo\n",
    // `this` can be ref or val, so A can be a CRef ref or a CVal val.
    "class Cell\n"
    "trait BoxCell[X]\n"
    "  new ref create()\n"
    "class CVal is BoxCell[Cell val]\n"
    "  new ref create() => None\n"
    "class CRef is BoxCell[Cell ref]\n"
    "  new ref create() => None\n"
    "class C\n"
    "  fun box f[\n"
    "    A: (BoxCell[this->Cell ref] #read & (CRef ref | CVal val))](): A\n"
    "  =>\n"
    "    A.create()\n",
    "class Cell\n"
    "trait BoxCell[X]\n"
    "  new ref create()\n"
    "class CVal is BoxCell[Cell val]\n"
    "  new ref create() => None\n"
    "class CRef is BoxCell[Cell ref]\n"
    "  new ref create() => None\n"
    "class C\n"
    "  fun box f[A: BoxCell[this->Cell ref] #read,\n"
    "    B: (A & (CRef ref | CVal val))](): B\n"
    "  =>\n"
    "    B.create()\n",
    // Return position (A iso | A val) has no pointwise ^.
    "interface Make\n"
    "  new ref create()\n"
    "primitive P\n"
    "  fun f[A: Make #any](): (A iso | A val) => A.create()\n",
    // Enclosed iftype inside non-iftype control expression must not drive
    // forward-referenced sibling recovery on B: A (both direct and under an
    // outer iftype). Uses A: Make #any and A <: Make iso so B iso^ <: B would
    // compile if recovery erroneously used the inner iftype scope.
    "interface Make\n"
    "  new ref create()\n"
    "primitive P\n"
    "  fun f[A: Make #any, B: A](c: Bool, fb: B): B^ =>\n"
    "    if c then\n"
    "      iftype A <: Make iso then B.create() else consume fb end\n"
    "    else\n"
    "      consume fb\n"
    "    end\n",
    "interface Make\n"
    "  new ref create()\n"
    "primitive P\n"
    "  fun f[A: Make #any, B: A, C: Any #any](cond: Bool, fb: B): B^ =>\n"
    "    iftype C <: Any #any then\n"
    "      if cond then\n"
    "        iftype A <: Make iso then B.create() else consume fb end\n"
    "      else\n"
    "        consume fb\n"
    "      end\n"
    "    else\n"
    "      consume fb\n"
    "    end\n",
    // Unsimplified viewpoints.
    "interface Make\n"
    "  new ref create()\n"
    "class C\n"
    "  fun box f[A: Make ref](): this->A => A.create()\n",
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun box f(): this->Foo ref => Foo\n"
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "function body isn't the result type");
  }

  // Enclosed iftype inside non-iftype control expression must not drive
  // recovery during field assignment either (x: B iso fits B #any and is
  // sendable, so erroneous recovery to B iso^ would compile).
  {
    const char* write_safe_src =
      "interface MakeTrn\n"
      "  new trn create()\n"
      "class Holder[A: Any #any]\n"
      "  var f: A\n"
      "  new create(init: A) => f = consume init\n"
      "primitive P\n"
      "  fun f[A: MakeTrn #any, B: A](h: Holder[B] trn, c: Bool,\n"
      "    x: B iso)\n"
      "  =>\n"
      "    h.f = if c then\n"
      "      iftype A <: MakeTrn iso then B.create() else consume x end\n"
      "    else\n"
      "      consume x\n"
      "    end\n"
      "    None\n";
    TearDown();
    SetUp();
    TEST_ERRORS_1(write_safe_src, "right side must be a subtype of left side");
  }

  // Constructable type parameter whose declared capset is undecided refuses
  // recovery even toward a concrete nominal target.
  {
    const char* refused_src =
      "class W[A]\n"
      "interface GrowTwo[A]\n"
      "  fun f(): GrowTwo[W[A]]\n"
      "interface GrowThree[A]\n"
      "  fun f(): GrowThree[W[A]]\n"
      "class Impl\n"
      "  new ref create() => None\n"
      "  fun f(): GrowThree[W[U8]] => f()\n"
      "primitive P\n"
      "  fun f[A: (Impl #read & GrowTwo[U8] #read)](): Impl val =>\n"
      "    A.create()\n";
    TearDown();
    SetUp();
    TEST_ERRORS_1(refused_src,
      "can't apply capability 'ref' to type parameter 'A'");
  }

  // Direct API check for value_type_safe (write-safety) with an enclosed
  // iftype inside a non-iftype control expression, and for
  // is_subtype_ignore_cap with a TK_STRUCT against union, narrowed
  // intersection, and repeated-alias DAG constraints (with errorf non-NULL).
  {
    const char* api_src =
      "interface MakeTrn\n"
      "  new trn create()\n"
      "struct S\n"
      "struct OtherS\n"
      "type SVal is S val\n"
      "class Box[T]\n"
      "type RecAlias is (Box[RecAlias] val | U8)\n"
      "primitive P\n"
      "  fun check_if[A: MakeTrn #read, B: A](c: Bool, x: B val,\n"
      "    b_target: B)\n"
      "  =>\n"
      "    let v = if c then\n"
      "      iftype A <: MakeTrn val then B.create() else x end\n"
      "    else\n"
      "      x\n"
      "    end\n"
      "  fun check_sub[P1: S val, U: (P1 | U8), B: (U8 | Bool),\n"
      "    D: SVal, N: OtherS #any, R: RecAlias](\n"
      "    u: U, b: B, d: D, n: N, r: R, s_ref: S ref)\n"
      "  =>\n"
      "    iftype D <: SVal then\n"
      "      let d_dag: D = d\n"
      "      None\n"
      "    end\n"
      "    iftype N <: OtherS val then\n"
      "      let n_isect: N = n\n"
      "      None\n"
      "    end\n";
    TearDown();
    SetUp();
    TEST_COMPILE(api_src);

    ast_t* prim = lookup_type("P");
    ASSERT_NE((void*)NULL, prim);
    ast_t* fn = lookup_in(prim, "check_if");
    ASSERT_NE((void*)NULL, fn);
    ast_t* assign = ast_child(ast_childidx(fn, 7));
    ast_t* if_expr = ast_childidx(assign, 1);
    ast_t* b_target = type_of("b_target");
    ASSERT_NE((void*)NULL, b_target);

    auto check_sendable = [](ast_t*, ast_t*, ast_t* type,
      pass_opt_t* check_opt) -> guard_rel_t
    {
      return (type != NULL) ? sendable_3val(type, check_opt) : GUARD_REL_NO;
    };
    EXPECT_EQ(GUARD_REL_NO, value_type_safe(&opt, if_expr, ast_type(if_expr),
      b_target, check_sendable, NULL));

    EXPECT_TRUE(is_subtype_ignore_cap(type_of("s_ref"), type_of("u"), NULL,
      &opt));
    errorframe_t dag_err = NULL;
    EXPECT_TRUE(is_subtype_ignore_cap(type_of("s_ref"), type_of("d_dag"),
      &dag_err, &opt));
    errorframe_discard(&dag_err);
    errorframe_t err = NULL;
    EXPECT_FALSE(is_subtype_ignore_cap(type_of("s_ref"), type_of("b"), &err,
      &opt));
    EXPECT_NE((void*)NULL, err);
    errorframe_discard(&err);
    EXPECT_FALSE(is_subtype_ignore_cap(type_of("s_ref"), type_of("n_isect"),
      &err, &opt));
    EXPECT_NE((void*)NULL, err);
    errorframe_discard(&err);
    EXPECT_FALSE(is_subtype_ignore_cap(type_of("s_ref"), type_of("r"), &err,
      &opt));
    errorframe_discard(&err);
  }

  // Modifier replay targets whose aliased base caps are non-lifting or mixed.
  {
    const char* bang_src =
      "class Other\n"
      "interface Make\n"
      "  new ref create()\n"
      "type Aliased[X: Any #any*] is X!\n"
      "primitive P\n"
      "  fun f_tag[A: (Make iso | Other ref), B: (A & Make #any)](fb: B!) =>\n"
      "    iftype B <: Make #any then\n"
      "      let b_bang_tag: B! = fb\n"
      "      None\n"
      "    end\n"
      "  fun f_iso_tag[T: Make #any*](fb: T!) =>\n"
      "    iftype T <: Make iso then\n"
      "      let t_bang_iso: T! = fb\n"
      "      None\n"
      "    end\n"
      "  fun f_view_iso_tag[K: Other ref, T: Make #send*](fb: K->T!) =>\n"
      "    iftype T <: Make iso then\n"
      "      let k_t_bang: K->T! = fb\n"
      "      None\n"
      "    end\n"
      "  fun f_sib_iso[A: Make #any*, B: A!](fb_sib_iso: B) =>\n"
      "    iftype A <: Make iso then\n"
      "      let b_sib_iso: B = fb_sib_iso\n"
      "      None\n"
      "    end\n"
      "  fun f_sib_iso_eph[A: Make #any*, B: A!](fb_sib_eph: B) =>\n"
      "    iftype A <: Make iso^ then\n"
      "      let b_sib_eph: B = consume fb_sib_eph\n"
      "      None\n"
      "    end\n"
      "  fun f_trn_box[T: Make #any*](fb: T!) =>\n"
      "    iftype T <: Make trn then\n"
      "      let t_bang_trn: T! = fb\n"
      "      None\n"
      "    end\n"
      "  fun f_box[T: Make #any](fb: T!) =>\n"
      "    iftype T <: Make trn then\n"
      "      let t_bang_box: T! = fb\n"
      "      None\n"
      "    end\n"
      "  fun f_bang2[T: Make #any*](fb: Aliased[T]!) =>\n"
      "    iftype T <: Make iso^ then\n"
      "      let t_bang2: Aliased[T]! = fb\n"
      "      None\n"
      "    end\n";
    TearDown();
    SetUp();
    TEST_COMPILE(bang_src);

    EXPECT_EQ((void*)NULL,
      newref_target_type(type_of("b_bang_tag"), NULL, &opt));
    EXPECT_EQ((void*)NULL,
      newref_target_type(type_of("t_bang_iso"), NULL, &opt));
    EXPECT_EQ((void*)NULL,
      newref_target_type(type_of("k_t_bang"), NULL, &opt));
    EXPECT_EQ((void*)NULL,
      newref_target_type(type_of("b_sib_iso"), NULL, &opt));

    // Unnarrowed parameter B inside `iftype A <: Make iso` preserves `!` on A!.
    ast_t* prim = lookup_type("P");
    ASSERT_NE((void*)NULL, prim);
    ast_t* f_sib_iso = lookup_in(prim, "f_sib_iso");
    ASSERT_NE((void*)NULL, f_sib_iso);
    ast_t* sib_then = ast_childidx(ast_child(ast_child(
      ast_childidx(f_sib_iso, 7))), 2);
    ast_t* sib_pos = ast_child(sib_then);
    ast_t* fb_sib_iso = type_of("fb_sib_iso");
    ASSERT_NE((void*)NULL, fb_sib_iso);
    EXPECT_EQ((void*)NULL, newref_target_type(fb_sib_iso, sib_pos, &opt));

    // Same check after normalizing A!'s cap series so `!` is absorbed into
    // the capability.
    ast_t* b_def = (ast_t*)ast_data(fb_sib_iso);
    ASSERT_NE((void*)NULL, b_def);
    ast_t* b_con = ast_childidx(b_def, 1);
    type_normalize_caps(b_con);
    EXPECT_TRUE(cap_series_empty(b_con));
    EXPECT_EQ((void*)NULL, newref_target_type(fb_sib_iso, sib_pos, &opt));

    // Contrast: `iftype A <: Make iso^` makes A! -> iso (single lifting cap).
    ast_t* r_sib_eph = newref_target_type(type_of("b_sib_eph"), NULL, &opt);
    ASSERT_NE((void*)NULL, r_sib_eph);
    EXPECT_EQ(TK_ISO, type_cap(r_sib_eph));
    ast_free_unattached(r_sib_eph);

    EXPECT_EQ((void*)NULL,
      newref_target_type(type_of("t_bang_trn"), NULL, &opt));
    EXPECT_EQ((void*)NULL,
      newref_target_type(type_of("t_bang_box"), NULL, &opt));
    EXPECT_EQ((void*)NULL,
      newref_target_type(type_of("t_bang2"), NULL, &opt));
  }
}


TEST_F(RecoverTest, CanAutoRecover_SeveralEnclosingThis)
{
  // Each `this->` in a constraint belongs to another method, so each one varies
  // on its own.
  const char* four_levels =
    "class Cell\n"
    "trait H1[X]\n"
    "trait H2[X]\n"
    "trait H3[X]\n"
    "trait H4[X]\n"
    "class All4 is (H1[Cell val] & H2[Cell val] & H3[Cell val] &\n"
    "  H4[Cell val])\n"
    "  new ref create() => None\n"
    "class Box[T: Any #any*]\n"
    "primitive P\n"
    "  fun box f1[T1: H1[this->Cell ref] #read]() =>\n"
    "    object\n"
    "      fun box f2[T2: H2[this->Cell ref] #read]() =>\n"
    "        object\n"
    "          fun box f3[T3: H3[this->Cell ref] #read]() =>\n"
    "            object\n"
    "              fun box f4[T4: H4[this->Cell ref] #read]() =>\n"
    "                object\n"
    "                  fun g[A: All4 #any*,\n"
    "                    B: (Box[A] & (Box[All4 val] | Box[Cell])),\n"
    "                    C: (T1 | T2 | T3 | T4 | Box[A])](): A\n"
    "                  =>\n"
    "                    A.create()\n"
    "                end\n"
    "            end\n"
    "        end\n"
    "    end\n";

  TEST_COMPILE(four_levels);

  TearDown();
  SetUp();
  const char* five_levels =
    "class Cell\n"
    "trait H1[X]\n"
    "trait H2[X]\n"
    "trait H3[X]\n"
    "trait H4[X]\n"
    "trait H5[X]\n"
    "class All5 is (H1[Cell val] & H2[Cell val] & H3[Cell val] &\n"
    "  H4[Cell val] & H5[Cell val])\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun box f1[T1: H1[this->Cell ref] #read]() =>\n"
    "    object\n"
    "      fun box f2[T2: H2[this->Cell ref] #read]() =>\n"
    "        object\n"
    "          fun box f3[T3: H3[this->Cell ref] #read]() =>\n"
    "            object\n"
    "              fun box f4[T4: H4[this->Cell ref] #read]() =>\n"
    "                object\n"
    "                  fun box f5[T5: H5[this->Cell ref] #read]() =>\n"
    "                    object\n"
    "                      fun g[A: (T1 & T2 & T3 & T4 & T5 &\n"
    "                        All5 val)](): A\n"
    "                      =>\n"
    "                        All5\n"
    "                    end\n"
    "                end\n"
    "            end\n"
    "        end\n"
    "    end\n";

  TEST_COMPILE(five_levels);
}


TEST_F(RecoverTest, CantAutoRecover_IndeterminateTypeParamTarget)
{
  const char* preamble =
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  new ref create() => None\n"
    "  fun f(): GrowThree[W[U8]] => f()\n";

  const char* cases[] = {
    // Satisfiability of the single-cap constraint cannot be decided.
    "primitive P\n"
    "  fun f[T: (Impl val & GrowTwo[U8] val)](): T => Impl\n",
    // Indeterminate target inside a method specialization guard.
    "class G[A: Impl #read]\n"
    "  fun f() => None\n"
    "  fun f() iftype A <: (Impl val & GrowTwo[U8] val) =>\n"
    "    let x: A = Impl\n"
    "    None\n",
    // Forward-referenced sibling narrowing (B: A) with indeterminate A.
    "primitive P\n"
    "  fun f[A: Impl #read, B: A](fb: B): B =>\n"
    "    iftype A <: (Impl val & GrowTwo[U8] val) then\n"
    "      let x: B = B.create()\n"
    "      x\n"
    "    else\n"
    "      fb\n"
    "    end\n",
    // Reverse-dependent sibling indeterminacy under narrowing.
    "primitive P\n"
    "  fun f[A: Impl #read, B: (A & GrowTwo[U8] val)](fb: A): A =>\n"
    "    iftype A <: Impl val then A.create() else fb end\n",
    // Enclosing sibling iftype guard whose joint satisfiability with A's
    // narrowing is indeterminate.
    "interface Make\n"
    "  new ref create()\n"
    "primitive P\n"
    "  fun f[A: Make #read, B: (Impl #read & A)](fb: A): A =>\n"
    "    iftype A <: Make val then\n"
    "      iftype B <: (GrowTwo[U8] val | Make ref) then\n"
    "        A.create()\n"
    "      else\n"
    "        fb\n"
    "      end\n"
    "    else\n"
    "      fb\n"
    "    end\n",
    // Constructor calls under A <: Impl ref across declared-type positions
    // when the declared constraint is indeterminate.
    "primitive P\n"
    "  fun f[A: (Impl #read & GrowTwo[U8] #read)]() =>\n"
    "    iftype A <: Impl ref then\n"
    "      let x: A = A.create()\n"
    "      None\n"
    "    end\n",
    "primitive P\n"
    "  fun take[A: Any #any](x: A) => None\n"
    "  fun f[A: (Impl #read & GrowTwo[U8] #read)]() =>\n"
    "    iftype A <: Impl ref then\n"
    "      take[A](A.create())\n"
    "    end\n",
    "primitive P\n"
    "  fun take[A: Any #any](x: A) => None\n"
    "  fun f[A: (Impl #read & GrowTwo[U8] #read), B: Any #any](\n"
    "    c: Bool, a: A, b: B)\n"
    "  =>\n"
    "    iftype A <: Impl ref then\n"
    "      this~take[A](iftype B <: A then a else\n"
    "        if c then A.create() else a end\n"
    "      end)\n"
    "    end\n",
    // Viewpoint targets involving an indeterminate type parameter (both
    // identity K: Key ref and adapting K: Key val, plus indeterminate origin).
    "class Key\n"
    "primitive P\n"
    "  fun f[K: Key ref, A: (Impl val & GrowTwo[U8] val)](): K->A =>\n"
    "    Impl\n",
    "class Key\n"
    "primitive P\n"
    "  fun f[K: Key val, A: (Impl val & GrowTwo[U8] val)](): K->A =>\n"
    "    Impl\n",
    "primitive P\n"
    "  fun f[K: (Impl #read & GrowTwo[U8] #read), B: Impl #read]()\n"
    "    : val->(K->B ref)\n"
    "  =>\n"
    "    Impl\n",
    "primitive P\n"
    "  fun f[A: (Impl #read & GrowTwo[U8] #read)](fb: A): A =>\n"
    "    iftype A <: Impl ref then A.create() else fb end\n",
    "primitive P\n"
    "  fun f[A: (Impl #read & GrowTwo[U8] #read)](fb: A): A =>\n"
    "    iftype A <: Impl ref then\n"
    "      return A.create()\n"
    "    end\n"
    "    fb\n",
    "class G[A: (Impl #read & GrowTwo[U8] #read)]\n"
    "  fun f(x: A) => None\n"
    "  fun f(x: A = Impl) iftype A <: Impl ref => None\n",
    "primitive P\n"
    "  fun f[A: (Impl #read & GrowTwo[U8] #read)]() =>\n"
    "    iftype A <: Impl ref then\n"
    "      let arr: Array[A] = [as A: A.create()]\n"
    "      None\n"
    "    end\n",
    "primitive P\n"
    "  fun f[A: (Impl #read & GrowTwo[U8] #read)]() =>\n"
    "    iftype A <: Impl ref then\n"
    "      let lam = {()(x: A = A.create()) => x}\n"
    "      None\n"
    "    end\n",
    // Control-flow indeterminate cases across assignment, call arg, return,
    // default param, array element, and struct-branch positions.
    "primitive P\n"
    "  fun f[A: (Impl #read & GrowTwo[U8] #read)](c: Bool, a: A) =>\n"
    "    iftype A <: Impl ref then\n"
    "      let x: A = if c then A.create() else a end\n"
    "      None\n"
    "    end\n",
    "primitive P\n"
    "  fun take[A: Any #any](x: A) => None\n"
    "  fun f[A: (Impl #read & GrowTwo[U8] #read)](c: Bool, a: A) =>\n"
    "    iftype A <: Impl ref then\n"
    "      take[A](if c then A.create() else a end)\n"
    "    end\n",
    "primitive P\n"
    "  fun f[A: (Impl #read & GrowTwo[U8] #read)](c: Bool, a: A): A =>\n"
    "    iftype A <: Impl ref then\n"
    "      return if c then A.create() else a end\n"
    "    end\n"
    "    a\n",
    "class G[A: (Impl #read & GrowTwo[U8] #read)]\n"
    "  fun f(x: A) => None\n"
    "  fun f(x: A = if true then Impl else Impl end)\n"
    "    iftype A <: Impl ref\n"
    "  =>\n"
    "    None\n",
    "primitive P\n"
    "  fun f[A: (Impl #read & GrowTwo[U8] #read)](c: Bool, a: A) =>\n"
    "    iftype A <: Impl ref then\n"
    "      let arr: Array[A] = [as A: if c then A.create() else a end]\n"
    "      None\n"
    "    end\n",
    "struct S\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[A: (Impl val & GrowTwo[U8] val)](c: Bool, s: S val): A =>\n"
    "    if c then S else s end\n",
    // Nested already-fitting if inside outer iftype.
    "primitive P\n"
    "  fun f[A: (Impl #read & GrowTwo[U8] #read), B: Any #any](\n"
    "    c2: Bool, a: A, b: B)\n"
    "  =>\n"
    "    iftype A <: Impl ref then\n"
    "      let y: A = iftype B <: A then b else\n"
    "        if c2 then A.create() else a end\n"
    "      end\n"
    "      None\n"
    "    end\n",
    // Control-flow field assignment with indeterminate target (must report
    // exactly 1 error, with no cascading write-safety error).
    "class Holder[A: (Impl val & GrowTwo[U8] val)]\n"
    "  var f: A\n"
    "  new create(init: A) => f = init\n"
    "  fun ref update(c: Bool, fb: A) =>\n"
    "    f = if c then Impl else fb end\n",
  };

  for(const char* body : cases)
  {
    std::string src = std::string(preamble) + body;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "can't determine whether this constructor call recovers");
  }

  // Speculative type-argument inference suppresses indeterminate errors when
  // probing an indeterminate outer type parameter.
  {
    std::string sup_src = std::string(preamble) +
      "primitive P\n"
      "  fun pair[X: Any #any](a: X, b: X) => None\n"
      "  fun infer_indet[A: (Impl val & GrowTwo[U8] val)](a: A) =>\n"
      "    pair(a, Impl)\n";
    TearDown();
    SetUp();
    TEST_ERRORS_1(sup_src.c_str(),
      "the arguments give conflicting types for type parameter 'X'");
  }

  // Partial application checks a direct iftype branch by branch, but excludes
  // a top-level non-iftype control-flow bound argument (per spec). Normal
  // calls check top-level `if` even when the branch already fits `A`.
  {
    const char* trn_preamble =
      "class W[A]\n"
      "interface GrowTwo[A]\n"
      "  fun f(): GrowTwo[W[A]]\n"
      "interface GrowThree[A]\n"
      "  fun f(): GrowThree[W[A]]\n"
      "class Impl\n"
      "  new trn create() => None\n"
      "  fun f(): GrowThree[W[U8]] => f()\n"
      "primitive P\n"
      "  fun take[X: Any #any](x: X) => None\n";

    std::string partial_if_src = std::string(trn_preamble) +
      "  fun f[A: (Impl trn & GrowTwo[U8] trn)](c: Bool, a: A) =>\n"
      "    this~take[A](if c then Impl else consume a end)\n";
    TearDown();
    SetUp();
    TEST_ERRORS_1(partial_if_src.c_str(),
      "argument not assignable to parameter");

    std::string partial_iftype_src = std::string(trn_preamble) +
      "  fun f[A: (Impl trn & GrowTwo[U8] trn)](a: A) =>\n"
      "    this~take[A](iftype A <: Impl trn then Impl else consume a end)\n";
    TearDown();
    SetUp();
    TEST_ERRORS_1(partial_iftype_src.c_str(),
      "can't determine whether this constructor call recovers");

    std::string call_if_src = std::string(trn_preamble) +
      "  fun f[A: (Impl trn & GrowTwo[U8] trn)](c: Bool, a: A) =>\n"
      "    take[A](if c then Impl else consume a end)\n";
    TearDown();
    SetUp();
    TEST_ERRORS_1(call_if_src.c_str(),
      "can't determine whether this constructor call recovers");
  }

  // The value of the first branch leaves as an A, and ponyc can't decide which
  // types A can have. That error comes first.
  TearDown();
  SetUp();
  std::string leaves = std::string(preamble) +
    "primitive P\n"
    "  fun take[A: Any #any](x: A) => None\n"
    "  fun f[A: (Impl #read & GrowTwo[U8] #read), B: Any #any](\n"
    "    c: Bool, a: A, b: B)\n"
    "  =>\n"
    "    iftype A <: Impl ref then\n"
    "      this~take[A](iftype B <: A then b else\n"
    "        if c then A.create() else a end\n"
    "      end)\n"
    "    end\n";
  TEST_ERRORS_1(leaves.c_str(), "ponyc can't tell if a value can be both A ref "
    "and Impl ref");
}

TEST_F(RecoverTest, CanAutoRecover_ReverseSiblingTypeParamTarget)
{
  const char* src =
    "interface Make\n"
    "  new ref create()\n"
    "interface Other\n"
    "  fun tag ping()\n"
    "class Impl is (Make & Other)\n"
    "  new ref create() => None\n"
    "  fun tag ping() => None\n"
    "struct S\n"
    "  new ref create() => None\n"
    "  new trn create_trn() => None\n"
    "class Box[T: Any #any*]\n"
    "class Key\n"
    "class IsoHolder[A: Impl #read, B: (Box[A] & Box[Impl val])]\n"
    "  var f: A\n"
    "  new iso create() => f = A.create()\n"
    "  fun ref update() => f = A.create()\n"
    "class IsoHolderIso[A: Impl #any, B: (Box[A] & Box[Impl iso])]\n"
    "  var f: A\n"
    "  new iso create() => f = A.create()\n"
    "  fun ref update() => f = A.create()\n"
    "class CrossScope[A: Make #read]\n"
    "  fun rev[B: (Box[A] & Box[Impl val])](): A => A.create()\n"
    "class CrossScopeImpl[A: Impl #read]\n"
    "  fun rev[B: (Box[A] & Box[Impl val])](): A => A.create()\n"
    "class InferHolder[A: Impl #read, B: (Box[A] & Box[Impl val])]\n"
    "  fun id[T: A = A](x: T): T => consume x\n"
    "  fun pair[T: A](b: Box[T], y: T): T => consume y\n"
    "  fun rev_infer(): A => id(A.create())\n"
    "  fun rev_infer_pair(b: Box[A]): A => pair(b, A.create())\n"
    "  fun rev_infer_outer(c: Bool, fb: A): A =>\n"
    "    id(if c then A.create() else fb end)\n"
    "primitive P\n"
    "  fun take_make[A: Make #read](x: A) => None\n"
    "  fun rev_val[A: Impl #read, B: (Box[A] & Box[Impl val])](): A =>\n"
    "    A.create()\n"
    "  fun rev_iso[A: Impl #any, B: (Box[A] & Box[Impl iso])](): A =>\n"
    "    A.create()\n"
    "  fun rev_trn[A: Impl #any, B: (Box[A] & Box[Impl trn])](): A =>\n"
    "    A.create()\n"
    "  fun rev_make_val[A: Make #read, B: (Box[A] & Box[Impl val])](): A =>\n"
    "    A.create()\n"
    "  fun rev_let[A: Impl #read, B: (Box[A] & Box[Impl val])]() =>\n"
    "    let x: A = A.create()\n"
    "    None\n"
    "  fun rev_arg[A: Impl #read, B: (Box[A] & Box[Impl val])]() =>\n"
    "    take_make[A](A.create())\n"
    "  fun rev_return[A: Impl #read, B: Box[A]](fb: A): A =>\n"
    "    iftype B <: Box[Impl val] then\n"
    "      return A.create()\n"
    "    end\n"
    "    fb\n"
    "  fun rev_default[A: Impl #read,\n"
    "    B: (Box[A] & Box[Impl val])](x: A = A.create())\n"
    "  =>\n"
    "    None\n"
    "  fun rev_array[A: Impl #read, B: (Box[A] & Box[Impl val])]() =>\n"
    "    let arr: Array[A] = [as A: A.create(); A.create()]\n"
    "    None\n"
    "  fun rev_lambda_capture[A: Impl #read,\n"
    "    B: (Box[A] & Box[Impl val])]()\n"
    "  =>\n"
    "    let lam = {()(x: A = A.create()) => x}\n"
    "    None\n"
    "  fun rev_if[A: Impl #read, B: (Box[A] & Box[Impl val])](c: Bool): A =>\n"
    "    if c then A.create() else A.create() end\n"
    "  fun rev_concrete[A: Impl #read, B: (Box[A] & Box[Impl val])](): A =>\n"
    "    Impl\n"
    "  fun rev_concrete_iso[A: Impl #any,\n"
    "    B: (Box[A] & Box[Impl iso])](): A\n"
    "  =>\n"
    "    Impl\n"
    "  fun rev_concrete_trn[A: Impl #any,\n"
    "    B: (Box[A] & Box[Impl trn])](): A\n"
    "  =>\n"
    "    Impl\n"
    "  fun rev_isect[A: (Make #read & Other #read),\n"
    "    B: (Box[A] & Box[Impl val])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_unmod_narrow[A: Impl #any,\n"
    "    B: (Box[A] & Box[Impl val])](fb: A): A\n"
    "  =>\n"
    "    iftype A <: Impl #read then A.create() else consume fb end\n"
    "  fun box rev_this_partial[A: Impl #send,\n"
    "    B: (Box[A] & Box[this->Impl ref])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_struct_union[A: S #read, B: A](c: Bool, fb: A): A =>\n"
    "    iftype B <: S val then\n"
    "      if c then S.create() else S.create_trn() end\n"
    "    else\n"
    "      fb\n"
    "    end\n"
    "  fun rev_multihop[A: Make #read, B: Box[A],\n"
    "    C: (Box[B] & Box[Box[Impl val]])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_multihop_impl[A: Impl #read, B: Box[A],\n"
    "    C: (Box[B] & Box[Box[Impl val]])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_iftype[A: Impl #read, B: Box[A]](fb: A): A =>\n"
    "    iftype B <: Box[Impl val] then A.create() else fb end\n"
    "  fun rev_guard[A: Impl #read, B: Box[A]](fb: A): A => fb\n"
    "  fun rev_guard[A: Impl #read, B: Box[A]](fb: A): A\n"
    "    iftype B <: Box[Impl val]\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_mod_subject[A: Impl #any*, B: (Box[A] & Box[Impl val])](\n"
    "    fb: A!): A!\n"
    "  =>\n"
    "    iftype A! <: Impl #read then A.create() else fb end\n"
    "  fun box rev_this_val[A: Impl #read,\n"
    "    B: (Box[A] & Box[this->Impl val])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun box rev_captured_prim_this() =>\n"
    "    let o = object\n"
    "      fun f[A: Impl #send, B: (Box[A] & Box[this->Impl ref])](): A =>\n"
    "        A.create()\n"
    "    end\n"
    "    o.f[Impl val, Box[Impl val]]()\n"
    "  fun rev_nonrev_sib[D: Make #read, A: (Impl #read & D),\n"
    "    B: (Box[A] & Box[Impl val])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_view_target[K: Key ref, A: Impl #any,\n"
    "    B: (Box[A] & Box[Impl iso])](): K->A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_view_sib[A: Impl #any,\n"
    "    B: (Box[box->A] & Box[Impl val])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_iso_eph_only[A: Impl #any*,\n"
    "    B: (Box[A^] & Box[Impl iso^]),\n"
    "    C: (Box[A!] & Box[Impl iso])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun step1_forward_preserved[A: Make val,\n"
    "    B: (Box[A] & Box[Impl ref])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun iso_field_assign[A: Impl #read, B: (Box[A] & Box[Impl val])](\n"
    "    h: IsoHolder[A, B] iso)\n"
    "  =>\n"
    "    h.f = A.create()\n"
    "  fun iso_field_assign_iso[A: Impl #any, B: (Box[A] & Box[Impl iso])](\n"
    "    h: IsoHolderIso[A, B] iso)\n"
    "  =>\n"
    "    h.f = A.create()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let iv: Impl val = P.rev_concrete[Impl val, Box[Impl val]]()\n"
    "    P.rev_concrete_iso[Impl iso, Box[Impl iso]]()\n"
    "    P.rev_concrete_trn[Impl trn, Box[Impl trn]]()\n"
    "    P.rev_val[Impl val, Box[Impl val]]()\n"
    "    P.rev_iso[Impl iso, Box[Impl iso]]()\n"
    "    P.rev_trn[Impl trn, Box[Impl trn]]()\n"
    "    P.rev_let[Impl val, Box[Impl val]]()\n"
    "    P.rev_arg[Impl val, Box[Impl val]]()\n"
    "    P.rev_return[Impl val, Box[Impl val]](iv)\n"
    "    P.rev_default[Impl val, Box[Impl val]]()\n"
    "    P.rev_array[Impl val, Box[Impl val]]()\n"
    "    P.rev_lambda_capture[Impl val, Box[Impl val]]()\n"
    "    P.rev_if[Impl val, Box[Impl val]](true)\n"
    "    P.rev_unmod_narrow[Impl val, Box[Impl val]](iv)\n"
    "    P.rev_this_partial[Impl val, Box[Impl val]]()\n"
    "    P.rev_multihop_impl[Impl val, Box[Impl val], Box[Box[Impl val]]]()\n"
    "    P.rev_iftype[Impl val, Box[Impl val]](iv)\n"
    "    P.rev_guard[Impl val, Box[Impl val]](iv)\n"
    "    P.rev_mod_subject[Impl val, Box[Impl val]](iv)\n"
    "    P.rev_this_val[Impl val, Box[Impl val]]()\n"
    "    P.rev_captured_prim_this()\n"
    "    P.rev_nonrev_sib[Impl val, Impl val, Box[Impl val]]()\n"
    "    P.rev_view_target[Key ref, Impl iso, Box[Impl iso]]()\n"
    "    P.rev_view_sib[Impl val, Box[Impl val]]()\n"
    "    P.rev_iso_eph_only[Impl iso^, Box[Impl iso^], Box[Impl iso]]()\n"
    "    let ih = IsoHolder[Impl val, Box[Impl val]]\n"
    "    P.iso_field_assign[Impl val, Box[Impl val]](consume ih)\n"
    "    let ih_ref: IsoHolder[Impl val, Box[Impl val]] ref =\n"
    "      IsoHolder[Impl val, Box[Impl val]]\n"
    "    ih_ref.update()\n"
    "    let ihi = IsoHolderIso[Impl iso, Box[Impl iso]]\n"
    "    P.iso_field_assign_iso[Impl iso, Box[Impl iso]](consume ihi)\n"
    "    let ihi_ref: IsoHolderIso[Impl iso, Box[Impl iso]] ref =\n"
    "      IsoHolderIso[Impl iso, Box[Impl iso]]\n"
    "    ihi_ref.update()\n"
    "    let inf = InferHolder[Impl val, Box[Impl val]]\n"
    "    inf.rev_infer()\n"
    "    inf.rev_infer_pair(Box[Impl val])\n"
    "    inf.rev_infer_outer(true, iv)\n"
    "    CrossScopeImpl[Impl val].rev[Box[Impl val]]()\n";

  TEST_COMPILE_IR(src);
}

TEST_F(RecoverTest, CanAutoRecover_ReverseSiblingEphemeralTypeParamTarget)
{
  const char* src =
    "interface Make\n"
    "  new ref create()\n"
    "class Impl is Make\n"
    "  new ref create() => None\n"
    "class Box[T: Any #any*]\n"
    "type Eph[T: Any #any*] is T^\n"
    "type Alias[T: Any #any*] is T!\n"
    "primitive P\n"
    "  fun rev_star_val[A: Impl #any*, B: (Box[A] & Box[Impl val])](): A =>\n"
    "    A.create()\n"
    "  fun rev_star_iso_eph[A: Impl #any*,\n"
    "    B: (Box[A] & Box[Impl iso^])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_star_iso_eph_alias[A: Impl #any*,\n"
    "    B: (Box[A] & Box[Impl iso^])](): A!\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_star_alias_iso[A: Impl #any*,\n"
    "    B: (Box[A!] & Box[Impl iso])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_ephemeral_constraint[A: Impl #any,\n"
    "    B: (Box[A^] & Box[Impl iso^])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_star_trn_eph[A: Impl #any*,\n"
    "    B: (Box[A] & Box[Impl trn^])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_star_trn_eph_alias[A: Impl #any*,\n"
    "    B: (Box[A] & Box[Impl trn^])](): A!\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_star_alias_trn[A: Impl #any*,\n"
    "    B: (Box[A!] & Box[Impl trn])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_star_mixed_trn[A: Impl #any*,\n"
    "    B: (Box[A^] & Box[Impl trn^])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_series_consume_alias[A: Impl #any,\n"
    "    B: (Box[Alias[Eph[A]]] & Box[Impl iso])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_series_alias_consume[A: Impl #any*,\n"
    "    B: (Box[Eph[Alias[A]]] & Box[Impl iso^])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_make_star_val[A: Make #any*,\n"
    "    B: (Box[A] & Box[Impl val])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "  fun rev_make_star_alias[A: Make #any*,\n"
    "    B: (Box[A!] & Box[Impl iso])](): A\n"
    "  =>\n"
    "    A.create()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.rev_star_val[Impl val, Box[Impl val]]()\n"
    "    P.rev_star_iso_eph[Impl iso^, Box[Impl iso^]]()\n"
    "    P.rev_star_iso_eph_alias[Impl iso^, Box[Impl iso^]]()\n"
    "    P.rev_star_alias_iso[Impl iso^, Box[Impl iso]]()\n"
    "    P.rev_ephemeral_constraint[Impl iso, Box[Impl iso^]]()\n"
    "    P.rev_star_trn_eph[Impl trn^, Box[Impl trn^]]()\n"
    "    P.rev_star_trn_eph_alias[Impl trn^, Box[Impl trn^]]()\n"
    "    P.rev_star_alias_trn[Impl trn^, Box[Impl trn]]()\n"
    "    P.rev_star_mixed_trn[Impl trn, Box[Impl trn^]]()\n"
    "    P.rev_star_mixed_trn[Impl trn^, Box[Impl trn^]]()\n"
    "    P.rev_series_consume_alias[Impl iso, Box[Impl iso]]()\n"
    "    P.rev_series_alias_consume[Impl iso^, Box[Impl iso^]]()\n";

  TEST_COMPILE_IR(src);
}

TEST_F(RecoverTest, ReverseSiblingTargetEphemerality)
{
  const char* src =
    "class Impl\n"
    "  new ref create() => None\n"
    "struct S\n"
    "  new ref create() => None\n"
    "class Box[T: Any #any*]\n"
    "primitive P\n"
    "  fun t_iso_eph[A: Impl #any*, B: (Box[A] & Box[Impl iso^])](\n"
    "    p_iso_eph: A, p_iso_eph_bang: A!) => None\n"
    "  fun t_trn_eph[A: Impl #any*, B: (Box[A] & Box[Impl trn^])](\n"
    "    p_trn_eph: A, p_trn_eph_bang: A!) => None\n"
    "  fun t_mixed_trn[A: Impl #any*, B: (Box[A^] & Box[Impl trn^])](\n"
    "    p_mixed_trn: A) => None\n"
    "  fun t_iso[A: Impl #any*, B: (Box[A] & Box[Impl iso])](\n"
    "    p_iso: A) => None\n"
    "  fun t_trn[A: Impl #any*, B: (Box[A] & Box[Impl trn])](\n"
    "    p_trn: A) => None\n"
    "  fun t_val[A: Impl #any*, B: (Box[A] & Box[Impl val])](\n"
    "    p_val: A) => None\n"
    "  fun t_forced_iso[D: Impl #any*, A: D,\n"
    "    B: (Box[D] & Box[Impl iso])](p_forced_iso: A) => None\n"
    "  fun t_forced_iso_eph[D: Impl #any*, A: D,\n"
    "    B: (Box[D] & Box[Impl iso^])](p_forced_iso_eph: A) => None\n"
    "  fun t_forced_trn[D: Impl #any*, A: D,\n"
    "    B: (Box[D] & Box[Impl trn])](p_forced_trn: A) => None\n"
    "  fun t_forced_trn_eph[D: Impl #any*, A: D,\n"
    "    B: (Box[D] & Box[Impl trn^])](p_forced_trn_eph: A) => None\n"
    "  fun t_forced_val[D: Impl #any*, A: D,\n"
    "    B: (Box[D] & Box[Impl val])](p_forced_val: A) => None\n"
    "  fun t_iftype_mixed[A: S #any*](p_if_mixed: A) =>\n"
    "    iftype A^ <: S trn^ then\n"
    "      None\n"
    "    end\n"
    "  fun t_explicit_trn_eph[A: S trn](\n"
    "    p_exp_caret: A^)\n"
    "  =>\n"
    "    let call_caret = S.create()\n"
    "    None\n"
    "  fun t_explicit_cap_eph[A: S #any*](\n"
    "    p_exp_trn_caret: A trn^)\n"
    "  =>\n"
    "    let call_trn_caret = S.create()\n"
    "    None\n"
    "  fun t_consumed_iftype[A: Impl #any, B: Box[A]](\n"
    "    c1: Bool, c2: Bool, x: A, fb: A, p_target: A)\n"
    "  =>\n"
    "    let r: (A! | Impl ref) =\n"
    "      iftype B <: Box[Impl val] then\n"
    "        if c1 then Impl else x end\n"
    "      else\n"
    "        if c2 then Impl else fb end\n"
    "      end\n"
    "    None\n"
    "  fun t_consumed_iftype_direct[A: Impl #any, B: Box[A]](\n"
    "    x: A, p_target_direct: A)\n"
    "  =>\n"
    "    let r: (A! | Impl ref) =\n"
    "      iftype B <: Box[Impl val] then\n"
    "        Impl\n"
    "      elseif B <: Box[Impl trn] then\n"
    "        x\n"
    "      else\n"
    "        Impl\n"
    "      end\n"
    "    None\n";

  TEST_COMPILE(src);

  auto check_target = [&](const char* param_name, ast_t* pos,
    token_id expected_cap, token_id expected_eph)
  {
    SCOPED_TRACE(param_name);
    ast_t* t = type_of(param_name);
    ASSERT_NE((void*)NULL, t);
    ast_t* r = newref_target_type(t, pos, &opt);
    ASSERT_NE((void*)NULL, r);
    EXPECT_EQ(expected_cap, type_cap(r));
    EXPECT_EQ(expected_eph, type_eph(r));
    ast_free_unattached(r);
  };

  check_target("p_iso_eph", NULL, TK_ISO, TK_EPHEMERAL);
  check_target("p_iso_eph_bang", NULL, TK_ISO, TK_NONE);
  check_target("p_trn_eph", NULL, TK_TRN, TK_EPHEMERAL);
  check_target("p_trn_eph_bang", NULL, TK_TRN, TK_NONE);
  check_target("p_mixed_trn", NULL, TK_TRN, TK_EPHEMERAL);
  check_target("p_iso", NULL, TK_ISO, TK_NONE);
  check_target("p_trn", NULL, TK_TRN, TK_NONE);
  check_target("p_val", NULL, TK_VAL, TK_NONE);
  check_target("p_forced_iso", NULL, TK_ISO, TK_NONE);
  check_target("p_forced_iso_eph", NULL, TK_ISO, TK_EPHEMERAL);
  check_target("p_forced_trn", NULL, TK_TRN, TK_NONE);
  check_target("p_forced_trn_eph", NULL, TK_TRN, TK_EPHEMERAL);
  check_target("p_forced_val", NULL, TK_VAL, TK_NONE);

  ast_t* prim = lookup_type("P");
  ASSERT_NE((void*)NULL, prim);

  {
    ast_t* f = lookup_in(prim, "t_iftype_mixed");
    ASSERT_NE((void*)NULL, f);
    ast_t* iftype_then = ast_childidx(ast_child(ast_child(
      ast_childidx(f, 7))), 2);
    ast_t* pos = ast_child(iftype_then);
    check_target("p_if_mixed", pos, TK_TRN, TK_EPHEMERAL);
  }

  auto check_resolved = [&](const char* fn_name, const char* param_name,
    token_id expected_cap, token_id expected_eph)
  {
    SCOPED_TRACE(fn_name);
    ast_t* f = lookup_in(prim, fn_name);
    ASSERT_NE((void*)NULL, f);
    ast_t* body = ast_childidx(f, 7);
    ast_t* assign = ast_child(body);
    ast_t* call = ast_childidx(assign, 1);
    ast_t* target = type_of(param_name);
    ASSERT_NE((void*)NULL, target);
    ast_t* resolved = NULL;
    ast_t* rec = recovered_newref_type_resolved(target, call, NULL,
      &resolved, &opt);
    ASSERT_NE((void*)NULL, rec);
    ASSERT_NE((void*)NULL, resolved);
    EXPECT_EQ(expected_cap, type_cap(resolved));
    EXPECT_EQ(expected_eph, type_eph(resolved));
    ast_free_unattached(resolved);
    ast_free_unattached(rec);
  };

  check_resolved("t_explicit_trn_eph", "p_exp_caret", TK_TRN, TK_EPHEMERAL);
  check_resolved("t_explicit_cap_eph", "p_exp_trn_caret", TK_TRN,
    TK_EPHEMERAL);

  // Branch 1's iftype narrowing must not recover branch 2's Impl from ref.
  auto check_consumed_keeps_ref = [&](const char* fn_name,
    const char* target_name)
  {
    SCOPED_TRACE(fn_name);
    ast_t* f = lookup_in(prim, fn_name);
    ASSERT_NE((void*)NULL, f);
    ast_t* body = ast_childidx(f, 7);
    ast_t* assign = ast_child(body);
    ast_t* iftype_expr = ast_childidx(assign, 1);
    ast_t* target = type_of(target_name);
    ASSERT_NE((void*)NULL, target);
    ast_t* consumed = consumed_value_type(&opt, iftype_expr, target);
    ASSERT_NE((void*)NULL, consumed);

    bool has_ref = false;

    if(ast_id(consumed) == TK_UNIONTYPE)
    {
      for(ast_t* m = ast_child(consumed); m != NULL; m = ast_sibling(m))
      {
        if((ast_id(m) == TK_NOMINAL) && (type_cap(m) == TK_REF))
          has_ref = true;
      }
    } else if((ast_id(consumed) == TK_NOMINAL) &&
      (type_cap(consumed) == TK_REF)) {
      has_ref = true;
    }

    EXPECT_TRUE(has_ref);
    ast_free_unattached(consumed);
  };

  check_consumed_keeps_ref("t_consumed_iftype", "p_target");
  check_consumed_keeps_ref("t_consumed_iftype_direct", "p_target_direct");
}

TEST_F(RecoverTest, CantAutoRecover_ReverseSiblingTypeParamTarget)
{
  const char* preamble =
    "interface Make\n"
    "  new ref create()\n"
    "interface MakeArg\n"
    "  new ref create(x: Dummy ref)\n"
    "class Dummy\n"
    "  new ref create() => None\n"
    "class Impl is Make\n"
    "  var x: U32 = 0\n"
    "  new ref create() => None\n"
    "class Foo is Make\n"
    "  new ref create() => None\n"
    "struct S\n"
    "  new ref create() => None\n"
    "  new val create_val() => None\n"
    "  new trn create_trn() => None\n"
    "class Box[T: #any*]\n"
    "type MakeVal[X: Any #any*] is X val\n";

  struct ErrorCase
  {
    const char* body;
    const char* err;
  };

  const ErrorCase cases[] = {
    // Non-ephemeral iso/trn or mixed {iso, iso^} aliased return does not lift.
    {
      "primitive P\n"
      "  fun f[A: Make #any*, B: (Box[A^] & Box[Impl iso^])](): A! =>\n"
      "    A.create()\n",
      "function body isn't the result type"
    },
    // Non-ephemeral S trn field read must not fit ephemeral S trn^ target.
    {
      "class Holder\n"
      "  var s: S trn = S.create_trn()\n"
      "  fun trn f[A: S #any, B: A](c: Bool, fb: A^): A^ =>\n"
      "    iftype B <: S trn then\n"
      "      if c then S.create() else s end\n"
      "    else\n"
      "      consume fb\n"
      "    end\n",
      "a struct can't be a member of a union type"
    },
    {
      "class Holder\n"
      "  var s: S trn = S.create_trn()\n"
      "  fun trn f[A: S #any*](c: Bool): A ? =>\n"
      "    iftype A^ <: S trn^ then\n"
      "      if c then S.create() else s end\n"
      "    else\n"
      "      error\n"
      "    end\n",
      "a struct can't be a member of a union type"
    },
    {
      "class Holder\n"
      "  var s: S trn = S.create_trn()\n"
      "  fun trn f[A: S trn](c: Bool): A^ =>\n"
      "    if c then S.create() else s end\n",
      "a struct can't be a member of a union type"
    },
    {
      "class Holder\n"
      "  var s: S trn = S.create_trn()\n"
      "  fun trn f[A: S #any*](c: Bool): A trn^ =>\n"
      "    if c then S.create() else s end\n",
      "a struct can't be a member of a union type"
    },
    // Branch-local iftype narrowing does not apply in an enclosing if/while.
    {
      "primitive P\n"
      "  fun f[A: S #read, B: A](c: Bool): A =>\n"
      "    if c then\n"
      "      (iftype B <: S val then S.create() else S.create_val() end)\n"
      "    else\n"
      "      S.create_val()\n"
      "    end\n",
      "a struct can't be a member of a union type"
    },
    {
      "primitive P\n"
      "  fun f[A: S #read, B: A](c: Bool, c2: Bool): A ? =>\n"
      "    if c then\n"
      "      (iftype B <: S val then\n"
      "        if c2 then S.create() else S.create_val() end\n"
      "      else\n"
      "        error\n"
      "      end)\n"
      "    else\n"
      "      error\n"
      "    end\n",
      "a struct can't be a member of a union type"
    },
    {
      "primitive P\n"
      "  fun f[A: S #read, B: A](c: Bool, c2: Bool): A ? =>\n"
      "    while c do\n"
      "      iftype B <: S val then\n"
      "        break (if c2 then S.create() else S.create_val() end)\n"
      "      end\n"
      "      error\n"
      "    else\n"
      "      error\n"
      "    end\n",
      "a struct can't be a member of a union type"
    },
    {
      "primitive P\n"
      "  fun f[A: S #read](c: Bool, c2: Bool): A ? =>\n"
      "    if c then\n"
      "      (iftype A <: S val then\n"
      "        if c2 then S.create() else S.create_val() end\n"
      "      else\n"
      "        error\n"
      "      end)\n"
      "    else\n"
      "      error\n"
      "    end\n",
      "a struct can't be a member of a union type"
    },
    {
      "primitive P\n"
      "  fun f[A: S #read](c: Bool, c2: Bool): A ? =>\n"
      "    while c do\n"
      "      iftype A <: S val then\n"
      "        break (if c2 then S.create() else S.create_val() end)\n"
      "      end\n"
      "      error\n"
      "    else\n"
      "      error\n"
      "    end\n",
      "a struct can't be a member of a union type"
    },
    {
      "primitive P\n"
      "  fun f[A: S #read, B: A](c: Bool, c2: Bool, fb: A): A ? =>\n"
      "    if c then\n"
      "      (iftype B <: S val then\n"
      "        if c2 then A.create() else fb end\n"
      "      else\n"
      "        error\n"
      "      end)\n"
      "    else\n"
      "      error\n"
      "    end\n",
      "function body isn't the result type"
    },
    // Written capabilities inside a cap-converting alias must not narrow A.
    {
      "primitive P\n"
      "  fun f[A: Impl #any*,\n"
      "    B: (Box[A] & (Box[Impl trn] | Box[Impl iso^])),\n"
      "    C: (Box[MakeVal[A trn]] & Box[Impl val])](): A\n"
      "  =>\n"
      "    A.create()\n",
      "function body isn't the result type"
    },
    {
      "class BoxNew\n"
      "  new box create() => None\n"
      "primitive P\n"
      "  fun f[A: BoxNew #send,\n"
      "    B: (Box[MakeVal[A val]] & Box[BoxNew val])](): A\n"
      "  =>\n"
      "    A.create()\n",
      "function body isn't the result type"
    },
    // A^, MakeVal[A^], and val->A^ on #any* must not drop iso^ / trn^.
    {
      "primitive P\n"
      "  fun f[A: Impl #any*,\n"
      "    B: (Box[A^] & (Box[Impl iso^] | Box[Impl val])),\n"
      "    C: (Box[A!] & (Box[Impl iso] | Box[Impl val]))](): A\n"
      "  =>\n"
      "    A.create()\n",
      "function body isn't the result type"
    },
    {
      "primitive P\n"
      "  fun f[A: Impl #any*,\n"
      "    B: (Box[A] & (Box[Impl iso^] | Box[Impl val])),\n"
      "    C: (Box[MakeVal[A^]] & Box[Impl val])](): A\n"
      "  =>\n"
      "    A.create()\n",
      "function body isn't the result type"
    },
    {
      "primitive P\n"
      "  fun f[A: Impl #any*,\n"
      "    B: (Box[A] & (Box[Impl iso^] | Box[Impl val])),\n"
      "    C: (Box[val->A^] & Box[Impl val])](): A\n"
      "  =>\n"
      "    A.create()\n",
      "function body isn't the result type"
    },
    // Viewpoint in reverse sibling cannot fix A when multiple caps collapse
    // (val->A == val allows iso and val; box->A == box allows trn, ref, box).
    {
      "primitive P\n"
      "  fun f[A: Make #any, B: (Box[val->A] & Box[Impl val])](): A =>\n"
      "    A.create()\n",
      "function body isn't the result type"
    },
    {
      "primitive P\n"
      "  fun f[A: Make #any, B: (Box[box->A] & Box[Impl box])](): A =>\n"
      "    A.create()\n",
      "function body isn't the result type"
    },
    // Non-constructable type parameter can instantiate to multi-cap union.
    {
      "primitive P\n"
      "  fun f[A: (Impl #any | Impl val),\n"
      "    B: (Box[A] & (Box[(Impl iso | Impl ref)] | Box[Impl val]))](): A\n"
      "  =>\n"
      "    Impl\n",
      "function body isn't the result type"
    },
    {
      "primitive P\n"
      "  fun f[A,\n"
      "    B: (Box[A] & (Box[(Impl iso | Impl ref)] | Box[Impl val]))](\n"
      "    fb: A): A\n"
      "  =>\n"
      "    iftype A <: Impl #any then Impl else consume fb end\n",
      "function body isn't the result type"
    },
    // Written capability override on A inside B does not constrain A's own cap.
    {
      "primitive P\n"
      "  fun f[A: Make #read, B: (Box[A val] & Box[Impl val])](): A =>\n"
      "    A.create()\n",
      "function body isn't the result type"
    },
    // B has a `this->`, which gives a ref, a val or a box.
    {
      "primitive P\n"
      "  fun box f[A: Make #read, B: (Box[A] & Box[this->Impl ref])](): A =>\n"
      "    A.create()\n",
      "function body isn't the result type"
    },
    // D leaves A a ref or a val, and B allows both.
    {
      "class C\n"
      "  fun box f[A: Make #read,\n"
      "    B: (Box[A] & Box[this->Impl ref]),\n"
      "    D: (Box[A] & (Box[Impl ref] | Box[Impl val]))](): A\n"
      "  =>\n"
      "    A.create()\n",
      "function body isn't the result type"
    },
    {
      "class IsoHolderTrn[A: Make #any, B: (Box[A] & Box[Impl trn])]\n"
      "  var f: A\n"
      "  new ref create() => f = A.create()\n"
      "primitive P\n"
      "  fun f[A: Make #any, B: (Box[A] & Box[Impl trn])](\n"
      "    h: IsoHolderTrn[A, B] iso)\n"
      "  =>\n"
      "    h.f = A.create()\n",
      "not safe to write right side to left side"
    },
    {
      "class InferHolder[A: Make #read, B: (Box[A] & Box[Impl box])]\n"
      "  fun id[T: A = A](x: T): T => consume x\n"
      "  fun f(): A => id(A.create())\n",
      "type argument is outside its constraint"
    },
    {
      "class InferHolder[A: Impl #read, B: (Box[A] & Box[Impl val])]\n"
      "  fun id[T: A = A](x: T): T => consume x\n"
      "  fun f(): A => id(Foo)\n",
      "type argument is outside its constraint"
    },
    {
      "primitive P\n"
      "  fun f[A: Make #any,\n"
      "    B: (Box[A] & (Box[Impl val] | Box[Impl iso]))](): A\n"
      "  =>\n"
      "    A.create()\n",
      "function body isn't the result type"
    },
    {
      "class ImplArg is MakeArg\n"
      "  new ref create(x: Dummy ref) => None\n"
      "primitive P\n"
      "  fun f[A: MakeArg #any, B: (Box[A] & Box[ImplArg iso])](d: Dummy ref)\n"
      "    : A\n"
      "  =>\n"
      "    A.create(d)\n",
      "function body isn't the result type"
    },
    {
      "primitive P\n"
      "  fun f[A: Make #read, B: (Box[A] & Box[Impl val])](): A =>\n"
      "    Foo\n",
      "function body isn't the result type"
    },
  };

  for(const ErrorCase& c : cases)
  {
    std::string src = std::string(preamble) + c.body;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), c.err);
  }

  // A new object fits these without a recovery.
  const char* const fits[] = {
    // A! is an Impl tag.
    "primitive P\n"
    "  fun f[A: Make #any*, B: (Box[A] & Box[Impl iso])](): A! =>\n"
    "    A.create()\n",

    // A! is an Impl box.
    "primitive P\n"
    "  fun f[A: Make #any*, B: (Box[A] & Box[Impl trn])](): A! =>\n"
    "    A.create()\n",

    "primitive P\n"
    "  fun f[A: Make #read, B: (Box[A] & Box[Impl box])](): A =>\n"
    "    A.create()\n",

    "primitive P\n"
    "  fun f[A: Make #read, B: (Box[A] & Box[Impl ref])](): A =>\n"
    "    A.create()\n",

    // If `this` is a ref, A is an Impl ref. Otherwise, no type argument fits.
    "primitive P\n"
    "  fun box f[A: Make #any, B: (Box[A] & Box[this->Impl ref]),\n"
    "    C: (Box[A] & Box[Impl ref])](): A\n"
    "  =>\n"
    "    A.create()\n"
  };

  for(const char* body : fits)
  {
    std::string src = std::string(preamble) + body;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  {
    const char* indet_cases[] = {
      "class W[A]\n"
      "interface GrowTwo[A]\n"
      "  fun f(): GrowTwo[W[A]]\n"
      "interface GrowThree[A]\n"
      "  fun f(): GrowThree[W[A]]\n"
      "class Impl\n"
      "  new ref create() => None\n"
      "class Box[T]\n"
      "  fun f(): GrowThree[W[U8]] => f()\n"
      "primitive P\n"
      "  fun f[A: Impl #read, B: (Box[A] val & Box[Impl val] val &\n"
      "    GrowTwo[U8] val)](): A\n"
      "  =>\n"
      "    A.create()\n",
      "class W[A]\n"
      "interface GrowTwo[A]\n"
      "  fun f(): GrowTwo[W[A]]\n"
      "interface GrowThree[A]\n"
      "  fun f(): GrowThree[W[A]]\n"
      "class Impl\n"
      "  new ref create() => None\n"
      "class Box[T]\n"
      "  fun f(): GrowThree[W[U8]] => f()\n"
      "primitive P\n"
      "  fun f[A: Impl #read, B: (Box[A] val & (Box[Impl val] val |\n"
      "    (Box[Impl ref] val & GrowTwo[U8] val)))](): A\n"
      "  =>\n"
      "    A.create()\n",
      // Indeterminate reverse sibling with a this-> viewpoint.
      "class W[A]\n"
      "interface GrowTwo[A]\n"
      "  fun f(): GrowTwo[W[A]]\n"
      "interface GrowThree[A]\n"
      "  fun f(): GrowThree[W[A]]\n"
      "class Impl\n"
      "  new ref create() => None\n"
      "class Box[T]\n"
      "  fun f(): GrowThree[W[U8]] => f()\n"
      "primitive P\n"
      "  fun box f[A: Impl #send, B: (Box[A] val & Box[this->Impl ref] val &\n"
      "    GrowTwo[U8] val)](): A\n"
      "  =>\n"
      "    A.create()\n",
      // Only C rules out a capability for A. Checking each type parameter that
      // names A, for each capability, takes more checks than the limit allows.
      "class Impl\n"
      "  new ref create() => None\n"
      "class Box[T: Any #any*]\n"
      "trait TBox[T: Any #any*]\n"
      "primitive P\n"
      "  fun f[A: Impl #any*, B1: Box[A], B2: Box[A], B3: Box[A], B4: Box[A],\n"
      "    B5: Box[A], B6: Box[A], B7: Box[A], B8: Box[A], B9: Box[A],\n"
      "    B10: Box[A], B11: Box[A], B12: Box[A],\n"
      "    C: (Box[A] & K), K: (Box[Impl val] | TBox[Impl val])](): A\n"
      "  =>\n"
      "    A.create()\n",
    };

    for(const char* indet_src : indet_cases)
    {
      SCOPED_TRACE(indet_src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(indet_src,
        "can't determine whether this constructor call recovers");
    }
  }
}

static const char* const forced_typearg_preamble =
    "class Impl\n"
    "  new ref create() => None\n"
    "class Other\n"
    "  new ref create() => None\n"
    "class Box[T]\n"
    "class Pair[T, U]\n"
    "actor ABox[T]\n"
    "primitive PBox[T]\n"
    "trait TB[T]\n"
    "interface IB[T]\n"
    "  fun m(x: T)\n"
    "type BoxAlias[T] is Box[T]\n"
    "type ImplVal is Impl val\n";

TEST_F(RecoverTest, CanAutoRecover_ForcedTypeArgument)
{
  const char* const ok[] = {
    // The constraints force the capability of `A` through `D`, through `B` and
    // `K` together, or directly when `A` isn't constructable.
    "primitive P\n"
      "  fun f[D: Impl #read, A: D, B: (Box[D] & Box[Impl val])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[A: Impl #read, K: Impl #read, B: (Pair[A, K] &\n"
      "    (Pair[Impl val, Impl val] | Pair[Impl ref, Impl box])),\n"
      "    C: (Box[K] & Box[Impl val])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[A: Any #read, B: (Box[A] & Box[Impl val])](fb: A): A =>\n"
      "    iftype A <: Impl #read then Impl else fb end\n",
    // The type parameter that has the forced type, D or K, isn't constructable.
    "primitive P\n"
      "  fun f[D: Any #read, A: (Impl #read & D), B: (Box[D] &\n"
      "    Box[Impl val])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[A: Impl #read, K: Any #read, B: (Pair[A, K] &\n"
      "    (Pair[Impl val, Impl val] | Pair[Impl ref, Impl box])),\n"
      "    C: (Box[K] & Box[Impl val])](): A =>\n"
      "    A.create()\n",
    // Other capabilities.
    "primitive P\n"
      "  fun f[D: Impl #any, A: D, B: (Box[D] & Box[Impl iso])](): A^ =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[D: Impl #any, A: D, B: (Box[D] & Box[Impl trn])](): A^ =>\n"
      "    A.create()\n",
    // Other kinds of types.
    "primitive P\n"
      "  fun f[D: Any #read, A: (Impl #read & D),\n"
      "    B: (ABox[D] & ABox[Impl val])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[D: Any #read, A: (Impl #read & D),\n"
      "    B: (PBox[D] & PBox[Impl val])](): A =>\n"
      "    A.create()\n",
    "struct SBox[T]\n"
      "primitive P\n"
      "  fun f[D: Any #read, A: (Impl #read & D),\n"
      "    B: (Array[SBox[D] ref] & Array[SBox[Impl val] ref])](): A =>\n"
      "    A.create()\n",
    // The capability decides which constructors can be lifted, and which
    // arguments are safe.
    "class ImplB\n"
      "  new box create() => None\n"
      "class ImplA\n"
      "  new ref create(x: Impl trn) => None\n"
      "primitive P\n"
      "  fun f[D: ImplB #read, A: D, B: (Box[D] & Box[ImplB val])](): A =>\n"
      "    A.create()\n",
    "class ImplB\n"
      "  new box create() => None\n"
      "class ImplA\n"
      "  new ref create(x: Impl trn) => None\n"
      "primitive P\n"
      "  fun f[D: ImplA #any, A: D, B: (Box[D] &\n"
      "    Box[ImplA trn])](t: Impl trn): A^ =>\n"
      "    A.create(consume t)\n",
    // The type is in an alias, further inside, or further away, or another
    // member has a viewpoint.
    "primitive P\n"
      "  fun f[D: Any #read, A: (Impl #read & D),\n"
      "    B: (BoxAlias[D] & Box[ImplVal])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[D: Impl #read, E: D, A: E, B: (Box[D] &\n"
      "    Box[Impl val])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[D: Any #read, A: (Impl #read & D),\n"
      "    B: (Box[Box[D]] & Box[Box[Impl val]])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[D: Any #read, A: (Impl #read & D),\n"
      "    B: (Box[(D, D)] & Box[(Impl val, Impl val)])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[D: Any #read, A: (Impl #read & D),\n"
      "    B: Box[D], C: (B & Box[Impl val])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[D: Any #read, A: (Impl #read & D),\n"
      "    B: (Box[this->Impl val] & Box[D] & Box[Impl val])](): A =>\n"
      "    A.create()\n",
    // The constraint of `D` names `K`, which is the same.
    "type OrNone[T] is (T | None)\n"
      "primitive P\n"
      "  fun f[K: Impl #read, D: (OrNone[K] & Impl val),\n"
      "    B: (Box[K] & Box[D]), A: K](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[K: Impl #read, D: (K & (Impl val | Impl tag)),\n"
      "    A: K](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[K: Impl #read, D: (K & (Impl val | Impl tag)), A: K,\n"
      "    B: (Box[K] & Box[D])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[K: Any #read, D: (Impl val & (K | None)),\n"
      "    A: (Impl #read & K), B: (Box[K] & Box[D])](): A =>\n"
      "    A.create()\n",
    // Two type parameters are the same, and both constraints count.
    "primitive P\n"
      "  fun f[D: Impl #read, K: Impl val, A: D, B: (Box[D] &\n"
      "    Box[K])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[D: Impl #read, K: Impl val, A: D, B: (Box[K] &\n"
      "    Box[D])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[D: (Impl val | Impl ref), K: (Impl val | Impl box),\n"
      "    A: (Impl #read & D), B: (Box[D] & Box[K])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[D, K: Impl val, A: (Impl #read & D), B: (Box[D] &\n"
      "    Box[K])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[D, K: Impl val, A: (Impl #read & D), B: (Box[K] &\n"
      "    Box[D])](): A =>\n"
      "    A.create()\n",
    // Only one choice between the members of each union is left.
    "primitive P\n"
      "  fun f[A: Impl #read, K: Impl #read, B: (Pair[A, K] &\n"
      "    (Pair[Impl val, Impl val] | Pair[Impl ref, Impl box])),\n"
      "    C: (Box[K] & (Box[Impl val] | Box[Impl ref]))](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[A: Impl #any, K, B: (Pair[A, K] &\n"
      "    (Pair[Impl iso, U8] | Pair[Impl ref, U16])),\n"
      "    C: (Box[K] & (Box[U8] | Box[U32]))](): A^ =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[A: Impl #read, K, L, B: (Pair[A, K] &\n"
      "    (Pair[Impl val, U8] | Pair[Impl ref, U16])),\n"
      "    C: (Pair[K, L] & (Pair[U8, U8] | Pair[U16, U32])),\n"
      "    D: (Box[L] & (Box[U8] | Box[U16]))](): A =>\n"
      "    A.create()\n",
    // More than one choice is left, and `A` is a val in each one.
    "primitive P\n"
      "  fun f[A: Impl #read, K, B: (Pair[A, K] & (Pair[Impl val, U8] |\n"
      "    Pair[Impl val, U16] | Pair[Impl ref, U32])),\n"
      "    C: (Box[K] & (Box[U8] | Box[U16]))](): A =>\n"
      "    A.create()\n",
    // The unions are in aliases.
    "type Either is (Box[Impl val] | Box[Impl ref])\n"
      "type OneOf[X] is (Box[X] & Either)\n"
      "type Both[X, Y] is (Pair[X, Y] &\n"
      "  (Pair[Impl val, Impl val] | Pair[Impl ref, Impl box]))\n"
      "primitive P\n"
      "  fun f[A: Impl #read, K: Impl #read, B: Both[A, K],\n"
      "    C: OneOf[K]](): A =>\n"
      "    A.create()\n",
    // A member of a union is an alias, for one type or for another union.
    "type Two is (Box[Impl ref] | Box[Impl tag])\n"
      "primitive P\n"
      "  fun f[A: Impl #read, K: Impl #read, B: (Pair[A, K] &\n"
      "    (Pair[Impl val, Impl val] | Pair[Impl ref, Impl box])),\n"
      "    C: (Box[K] & (BoxAlias[Impl val] | Two))](): A =>\n"
      "    A.create()\n",
    // The members are actors or primitives, or have a struct as a type
    // argument.
    "actor APair[T, U]\n"
      "primitive PPair[T, U]\n"
      "struct SPair[T, U]\n"
      "primitive P\n"
      "  fun a[A: Impl #read, K, B: (APair[A, K] &\n"
      "    (APair[Impl val, U8] | APair[Impl ref, U16])),\n"
      "    C: (ABox[K] & (ABox[U8] | ABox[U32]))](): A =>\n"
      "    A.create()\n"
      "  fun p[A: Impl #read, K, B: (PPair[A, K] &\n"
      "    (PPair[Impl val, U8] | PPair[Impl ref, U16])),\n"
      "    C: (PBox[K] & (PBox[U8] | PBox[U32]))](): A =>\n"
      "    A.create()\n"
      "  fun s[A: Impl #read, K, B: (Array[SPair[A, K] ref] &\n"
      "    (Array[SPair[Impl val, U8] ref] |\n"
      "    Array[SPair[Impl ref, U16] ref])),\n"
      "    C: (Box[K] & (Box[U8] | Box[U32]))](): A =>\n"
      "    A.create()\n",
    // Another constraint names `B`, and `B` needs a concrete type argument.
    "primitive P\n"
      "  fun f[A: Impl #read, K, B: (Pair[A, K] &\n"
      "    (Pair[Impl val, U8] | Pair[Impl ref, U16])),\n"
      "    C: (Box[K] & (Box[U8] | Box[U32])), X: Box[B]](): A =>\n"
      "    A.create()\n",
    // A condition has the union. `B` doesn't need a concrete type argument, and
    // no other constraint names it.
    "primitive P\n"
      "  fun f[A: Impl #read, K, B: Any #any,\n"
      "    C: (Box[K] & (Box[U8] | Box[U32]))](fb: A): A =>\n"
      "    iftype B <: (Pair[A, K] &\n"
      "      (Pair[Impl val, U8] | Pair[Impl ref, U16]))\n"
      "    then A.create() else fb end\n",
    // The type parameters are in two lists, and the constraints come first.
    "class Q[C: (Box[K] & (Box[U8] | Box[U32])), K]\n"
      "  fun f[B: (Pair[A, K] & (Pair[Impl val, U8] | Pair[Impl ref, U16])),\n"
      "    A: Impl #read](): A =>\n"
      "    A.create()\n",
    // `B` has to be a union here. Its constraint names it, so none of the
    // members fits on its own.
    "interface Self[T]\n"
      "  fun self(x: T): T\n"
      "class G1[T] is Self[(G1[T] | G2[T])]\n"
      "  fun self(x: (G1[T] | G2[T])): (G1[T] | G2[T]) => x\n"
      "class G2[T] is Self[(G1[T] | G2[T])]\n"
      "  fun self(x: (G1[T] | G2[T])): (G1[T] | G2[T]) => x\n"
      "primitive P\n"
      "  fun f[A: Impl #read, B: (Self[B] & (G1[A] | G2[A])),\n"
      "    C: (Box[A] & Box[Impl val])](): A =>\n"
      "    A.create()\n"
      "  fun g() =>\n"
      "    f[Impl val, (G1[Impl val] | G2[Impl val]), Box[Impl val]]()\n",
    // `A` doesn't need a concrete type argument.
    "primitive P\n"
      "  fun f[A: Any #read, K, B: (Pair[A, K] &\n"
      "    (Pair[Impl val, U8] | Pair[Impl ref, U16])),\n"
      "    C: (Box[K] & (Box[U8] | Box[U32]))](fb: A): A =>\n"
      "    iftype A <: Impl #read then Impl else fb end\n",
    // Only the choice for `C` says whether `K` fits its own constraint.
    "primitive P\n"
      "  fun f[A: Impl #read, K: (Box[Impl val] | Box[Impl ref]),\n"
      "    B: (Box[K] & Box[Box[A]]),\n"
      "    C: (Box[K] & (Box[Box[Impl val]] | Box[U8]))](): A =>\n"
      "    A.create()\n",
    // The order of the type parameters makes no difference.
    "primitive P\n"
      "  fun f[K: Impl #read, A: K, X: (Box[K] & Box[A val])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[X: (Box[K] & Box[A val]), K: Impl #read, A: K](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[T0: Impl #read, T1: T0, T2: T1, T3: T2, T4: T3, T5: T4,\n"
      "    T6: T5, T7: T6, T8: T7, T9: T8, T10: T9, T11: T10, T12: T11,\n"
      "    T13: T12, T14: T13, T15: T14, T16: T15, T17: T16, T18: T17,\n"
      "    T19: T18, T20: T19, T21: T20, T22: T21, T23: T22, T24: T23,\n"
      "    T25: T24, T26: T25, T27: T26, T28: T27, T29: T28, A: T7,\n"
      "    B: (Box[T15] & Box[Impl val])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[T29: T28, T28: T27, T27: T26, T26: T25, T25: T24,\n"
      "    T24: T23, T23: T22, T22: T21, T21: T20, T20: T19, T19: T18,\n"
      "    T18: T17, T17: T16, T16: T15, T15: T14, T14: T13, T13: T12,\n"
      "    T12: T11, T11: T10, T10: T9, T9: T8, T8: T7, T7: T6, T6: T5,\n"
      "    T5: T4, T4: T3, T3: T2, T2: T1, T1: T0, T0: Impl #read, A: T7,\n"
      "    B: (Box[T15] & Box[Impl val])](): A =>\n"
      "    A.create()\n",
    // `K` and `A` are only known to be the same after `X` is replaced.
    "primitive P\n"
      "  fun f[Z: (Box[K] & Box[A val]), K: Impl #read, A: Impl #read,\n"
      "    X: Any #any, Y: (Box[X] & Box[Box[K]]),\n"
      "    W: (Box[X] & Box[Box[A]])](): A =>\n"
      "    A.create()\n",
    // The order of the members of the `&` makes no difference.
    "primitive P\n"
      "  fun f[A: Impl #read, K: Impl #read, B: (Box[A] & Box[K]),\n"
      "    C: (Box[K] & (Box[Impl val] | Box[Other val]))](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[A: Impl #read, K: Impl #read, B: (Box[K] & Box[A]),\n"
      "    C: (Box[K] & (Box[Impl val] | Box[Other val]))](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[A: Impl #read, K: Impl #read, B: (Box[A] & Box[K]),\n"
      "    C: (Box[K] & (Box[Impl val] | Box[Impl tag]))](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[A: Impl #read, K: Impl #read, B: (Box[K] & Box[A]),\n"
      "    C: (Box[K] & (Box[Impl val] | Box[Impl tag]))](): A =>\n"
      "    A.create()\n",
    // Only the type argument for a constructable type parameter satisfies it as
    // a constraint, so `D` and `E` are the same.
    "primitive P\n"
      "  fun f[E: Impl #read, D: E, A: D, B: (Box[D] &\n"
      "    Box[Impl val])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[E: Impl #read, D: E, A: E, B: (Box[D] &\n"
      "    Box[Impl val])](): A =>\n"
      "    A.create()\n",
    // One type has a type parameter in it that is only solved later, or that
    // the constraint of `X` solves.
    "primitive P\n"
      "  fun f[D: Impl #read, X: Pair[Impl val, None], B: (Box[X] &\n"
      "    Box[Pair[D, None]]), A: D, C: (Box[D] & Box[Impl val])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[D: Impl #read, A: D, X: Pair[Impl val, None], B: (Box[X] &\n"
      "    Box[Pair[D, None]])](): A =>\n"
      "    A.create()\n",
    // `X`, `R` and `S` are recursive types.
    "type R is Pair[(R | None), R]\n"
      "type S is Pair[(S | None), S]\n"
      "primitive P\n"
      "  fun f[D: Impl #read, A: D, C: (Box[D] & Box[Impl val]),\n"
      "    B: (Pair[D, R] & Pair[D, S])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[D: Impl #read, A: D, C: (Box[D] & Box[Impl val]),\n"
      "    X: Any #any, B: (Pair[D, X] & Pair[D, Box[(X |\n"
      "    None)]])](): A =>\n"
      "    A.create()\n",
    "type R is Pair[(R | None), R]\n"
      "primitive P\n"
      "  fun f[D: Impl #read, A: D, C: (Box[D] & Box[Impl val]),\n"
      "    B: (Pair[D, R] & Pair[D, R])](): A =>\n"
      "    A.create()\n",
    // Nothing connects `Z` to the other type parameters.
    "primitive P\n"
      "  fun f[Z: Any #any, D: Impl #read, A: D, B: (Box[D] &\n"
      "    Box[Impl val])](): A =>\n"
      "    A.create()\n",
    // The type parameters are in two lists, or a condition has the constraint.
    "class Q[D: Impl #read]\n"
      "  fun f[A: D, B: (Box[D] & Box[Impl val])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[D: Impl #read, A: D, B: Box[D]](fb: A): A =>\n"
      "    iftype B <: Box[Impl val] then A.create() else fb end\n",
    "primitive P\n"
      "  fun f[D: Impl #read, A: D, B: Box[D]](fb: A): A => fb\n"
      "  fun f[D: Impl #read, A: D,\n"
      "    B: Box[D]](fb: A): A iftype B <: Box[Impl val] =>\n"
      "    A.create()\n",
  };

  for(const char* body : ok)
  {
    SCOPED_TRACE(body);
    TearDown();
    SetUp();
    TEST_COMPILE((std::string(forced_typearg_preamble) + body).c_str());
  }

  // Each of the four levels has a `this->` of its own. Only `All4 val` can be
  // the type argument for `A`.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class Cell\n"
    "trait H1[X]\n"
    "trait H2[X]\n"
    "trait H3[X]\n"
    "trait H4[X]\n"
    "class All4 is (H1[Cell val] & H2[Cell val] & H3[Cell val] &\n"
    "  H4[Cell val])\n"
    "  new ref create() => None\n"
    "class Box[T: Any #any*]\n"
    "primitive P\n"
    "  fun box f1[T1: H1[this->Cell ref] #read]() =>\n"
    "    object\n"
    "      fun box f2[T2: H2[this->Cell ref] #read]() =>\n"
    "        object\n"
    "          fun box f3[T3: H3[this->Cell ref] #read]() =>\n"
    "            object\n"
    "              fun box f4[T4: H4[this->Cell ref] #read]() =>\n"
    "                object\n"
    "                  fun g[A: All4 #any*,\n"
    "                    B: (Box[A] & Box[All4 val]),\n"
    "                    C: (T1 | T2 | T3 | T4 | Box[A])](): A\n"
    "                  =>\n"
    "                    A.create()\n"
    "                end\n"
    "            end\n"
    "        end\n"
    "    end\n");

  // With type arguments, and with generated code.
  TearDown();
  SetUp();
  TEST_COMPILE_IR((std::string(forced_typearg_preamble) +
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[Impl val, Impl val, Box[Impl val]]()\n"
    "    P.g[Impl iso, Impl iso, Box[Impl iso]]()\n"
    "    P.h[Impl val, U8, Pair[Impl val, U8], Box[U8]]()\n"
    "primitive P\n"
    "  fun f[D: Impl #read, A: D, B: (Box[D] & Box[Impl val])](): A =>\n"
    "    A.create()\n"
    "  fun g[D: Impl #any, A: D, B: (Box[D] & Box[Impl iso])](): A^ =>\n"
    "    A.create()\n"
    "  fun h[A: Impl #read, K, B: (Pair[A, K] &\n"
    "    (Pair[Impl val, U8] | Pair[Impl ref, U16])),\n"
    "    C: (Box[K] & (Box[U8] | Box[U32]))](): A =>\n"
    "    A.create()\n").c_str());
}

TEST_F(RecoverTest, CantAutoRecover_ForcedTypeArgument)
{
  const char* const bad[] = {
    // Nothing forces one type.
    "primitive P\n"
      "  fun f[D: Impl #read, A: D](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[D: Impl #read, K: Impl #read, A: D, B: (Box[D] &\n"
      "    Box[K])](): A =>\n"
      "    A.create()\n",
    // The argument is safe for a trn, and not for the iso that is forced.
    "class ImplB\n"
      "  new box create() => None\n"
      "class ImplA\n"
      "  new ref create(x: Impl trn) => None\n"
      "primitive P\n"
      "  fun f[D: ImplA #any, A: D, B: (Box[D] &\n"
      "    Box[ImplA iso])](t: Impl trn): A^ =>\n"
      "    A.create(consume t)\n",
    // A type can be two instantiations of a trait or an interface.
    "primitive P\n"
      "  fun f[D: Impl #read, A: D, B: (TB[D] & TB[Impl val])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[D: Impl #read, A: D, B: (IB[D] & IB[Impl val])](): A =>\n"
      "    A.create()\n",
    // Two instantiations of an interface can be the same type when their type
    // arguments differ. So this forces nothing, although only `Impl val` fits
    // here.
    "primitive P\n"
      "  fun f[D: Impl #read, A: D, B: (Box[IB[D]] &\n"
      "    Box[IB[Impl val]])](): A =>\n"
      "    A.create()\n",
    // The type argument can be something else.
    "primitive P\n"
      "  fun f[D: Impl #read, A: D, B: ((Box[D] & Box[Impl val]) |\n"
      "    None)](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[A: Impl #read, K: Impl #read, B: (Pair[A, K] &\n"
      "    (Pair[Impl val, Impl val] | Pair[Impl ref, Impl box])),\n"
      "    C: (Box[K] & (Box[Impl val] | Box[Impl box]))](): A =>\n"
      "    A.create()\n",
    // `E` isn't constructable, so its type argument can be a union that has the
    // one for `D` in it.
    "primitive P\n"
      "  fun f[E: Any #read, D: E, A: (Impl #read & E), B: (Box[D] &\n"
      "    Box[Impl val])](): A =>\n"
      "    A.create()\n",
    // The constraint of `B` names `B`, and `B` can be `R`, which is a union. So
    // `A` can be `Impl ref`, although no member of `R` fits the constraint of
    // `B` on its own.
    "class P1[X, Y, Z]\n"
      "class P2[X, Y, Z]\n"
      "type R is (P1[R, (None | R), Impl ref] | P2[R, (None | R), Impl ref])\n"
      "primitive P\n"
      "  fun f[A: Impl #read, B: ((P1[B, (None | R), A] |\n"
      "    P2[B, (None | R), A] | Box[A]) & (R | Box[Impl val]))](): A =>\n"
      "    A.create()\n"
      "  fun g() => f[Impl ref, R]()\n",
    // The same with an interface that names `B`.
    "interface Self[T]\n"
      "  fun self(x: T): T\n"
      "class G1[T] is Self[(G1[T] | G2[T])]\n"
      "  fun self(x: (G1[T] | G2[T])): (G1[T] | G2[T]) => x\n"
      "class G2[T] is Self[(G1[T] | G2[T])]\n"
      "  fun self(x: (G1[T] | G2[T])): (G1[T] | G2[T]) => x\n"
      "class G3[T] is Self[G3[T]]\n"
      "  fun self(x: G3[T]): G3[T] => x\n"
      "primitive P\n"
      "  fun f[A: Impl #read, B: (Self[B] & (G1[A] | G2[A] | G3[A]) &\n"
      "    (G1[Impl ref] | G2[Impl ref] | G3[Impl val]))](): A =>\n"
      "    A.create()\n"
      "  fun g() => f[Impl ref, (G1[Impl ref] | G2[Impl ref])]()\n",
    // The capability in the type argument isn't the one of the type parameter.
    "primitive P\n"
      "  fun f[D: Impl #read, A: D, B: (Box[D val] & Box[Impl val])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[D: Impl #any, A: D, B: (Box[D!] & Box[Impl tag])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[D: Impl #read, A: D, X: Impl val, B: (Box[X] &\n"
      "    Box[D val])](): A =>\n"
      "    A.create()\n",
    // The enclosing `this` can be a ref, and then A can be an Impl ref.
    "primitive P\n"
      "  fun box f1[T1: Box[this->Impl ref] #read]() =>\n"
      "    object\n"
      "      fun g[A: Impl #read, K: Impl #read, B: (Pair[A, K] &\n"
      "        (Pair[Impl val, Impl val] | Pair[Impl ref, Impl val] |\n"
      "        Pair[Impl box, Impl box])), C: (Box[K] & Box[Impl val]),\n"
      "        E: (Box[A] & T1)](): A =>\n"
      "        A.create()\n"
      "    end\n",
    // `this->Impl ref` can be a box.
    "class Q\n"
      "  fun f[D: Impl #read, A: D, B: (Box[D] &\n"
      "    Box[this->Impl ref])](): A =>\n"
      "    A.create()\n",
    // The condition doesn't hold here.
    "primitive P\n"
      "  fun f[D: Impl #read, A: D, B: Box[D]](fb: A): A =>\n"
      "    iftype B <: Box[Impl val] then fb else A.create() end\n",
    // More than one capability is left.
    "primitive P\n"
      "  fun f[A: Impl #read, K, B: (Pair[A, K] &\n"
      "    (Pair[Impl val, U8] | Pair[Impl ref, U16])),\n"
      "    C: (Box[K] & (Box[U8] | Box[U16]))](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[A: Impl #read, K, B: (Pair[A, K] & (Pair[Impl val, U8] |\n"
      "    Pair[Impl box, U8] | Pair[Impl ref, U16])),\n"
      "    C: (Box[K] & (Box[U8] | Box[U32]))](): A =>\n"
      "    A.create()\n",
    // One type can be a `TB[Pair[A, K]]` and also either of the other two, so
    // this forces nothing.
    "primitive P\n"
      "  fun f[A: Impl #read, K, B: (TB[Pair[A, K]] &\n"
      "    (TB[Pair[Impl val, U8]] | TB[Pair[Impl ref, U16]])),\n"
      "    C: (Box[K] & Box[U8])](): A =>\n"
      "    A.create()\n",
    // `B` can be `(Pair[Impl val, U8] | Pair[Impl ref, U16])`. Then `X` can be
    // the first one, which makes `D` a val, and `Y` the second one.
    "primitive P\n"
      "  fun f[A: Impl #read, D: Impl #read, K, L, M: Any #any,\n"
      "    B: (M & (Pair[Impl val, U8] | Pair[Impl ref, U16])),\n"
      "    X: (B & Pair[D, K]), Y: (B & Pair[A, L]),\n"
      "    C: (Box[D] & Box[Impl val])](): A =>\n"
      "    A.create()\n"
  };

  for(const char* body : bad)
  {
    SCOPED_TRACE(body);
    TearDown();
    SetUp();
    TEST_ERRORS_1((std::string(forced_typearg_preamble) + body).c_str(),
      "function body isn't the result type");
  }

  // The type parameter has to be `Impl box`, which a new object fits without a
  // recovery.
  const char* const fits[] = {
    "primitive P\n"
      "  fun f[D: Impl #read, A: D, B: (Box[D] & Box[Impl box])](): A =>\n"
      "    A.create()\n",
    "primitive P\n"
      "  fun f[A: Any #read, B: (Box[A] & Box[Impl box])](fb: A): A =>\n"
      "    iftype A <: Impl #read then Impl else fb end\n"
  };

  for(const char* src : fits)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE((std::string(forced_typearg_preamble) + src).c_str());
  }
}

// Each type parameter doubles the size of the type for the next one. With 4 of
// them, the compiler can replace them all. With 10, it has to stop, also if it
// finds the largest one first.
TEST_F(RecoverTest, ForcedTypeArgumentsThatGrow)
{
  for(int count : {4, 10})
  {
    for(bool descending : {false, true})
    {
      SCOPED_TRACE(count);
      SCOPED_TRACE(descending);
      std::string src = std::string(forced_typearg_preamble) +
        "primitive P\n"
        "  fun f[D: Impl #read, A: D, X0: Any #any,\n"
        "    C: (Pair[D, X0] & Pair[Impl val, X0])";

      for(int i = 1; i <= count; i++)
      {
        int n = descending ? (count + 1 - i) : i;
        std::string x = "X" + std::to_string(n);
        std::string prev = "X" + std::to_string(n - 1);
        src += ",\n    " + x + ": Any #any, B" + std::to_string(n) +
          ": (Box[" + x + "] & Box[Pair[" + prev + ", " + prev + "]])";
      }

      src += "](): A =>\n    A.create()\n";
      TearDown();
      SetUp();

      if(count == 4)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(),
          "can't determine whether this constructor call recovers");
      }
    }
  }
}

// If no type argument fits a type parameter, ponyc can accept any value for it.
// Then a program that compiles doesn't show a recovery, so this looks at the
// target instead.
TEST_F(RecoverTest, TargetFromConstraintsTogether)
{
  struct { const char* typeparams; token_id cap; token_id eph; } cases[] = {
    // The constraints that `A` leads to don't fit together.
    {"X: Impl val, A: (Gen[X] val & Gen[U8] val)", TK_NONE, TK_NONE},
    {"X: Impl val, A: (Gen[X] val & Gen[Impl val] val)", TK_VAL, TK_NONE},
    {"A: Pair[X, Z] val, X: (Box[Y] & Box[Impl val]),\n"
      "    Z: (Box[Y] & Box[Impl ref]), Y: Impl #read", TK_NONE, TK_NONE},
    {"A: Pair[X, Z] val, X: (Box[Y] & Box[Impl val]), Z: Box[Y],\n"
      "    Y: Impl #read", TK_VAL, TK_NONE},
    // `B` rules out every `A`.
    {"A: Impl #read, B: (Box[A] & Box[Any val])", TK_NONE, TK_NONE},
    {"A: Impl #read, B: (Box[A] & Box[Impl val] & Box[Impl ref])", TK_NONE,
      TK_NONE},
    {"A: Impl #read, B: (Box[A] & Box[Impl val])", TK_VAL, TK_NONE},
    {"D: Impl #read, A: D, B: (Box[D] & Box[Any val])", TK_NONE, TK_NONE},
    {"A: Make #read, B: (Box[A] & Box[Make val])", TK_NONE, TK_NONE},
    {"A: Impl #read, B: (Box[A] & Box[Impl val]),\n"
      "    C: (Box[A] & Box[Impl ref])", TK_NONE, TK_NONE},
    // The constraint of `A` alone says that it's a val, so `B` doesn't matter.
    {"A: Impl val, B: (Box[A] & Box[Any val])", TK_VAL, TK_NONE},
    // `Y` has to be an Impl val, and only some `X` allow that.
    {"X, Y: (X & Impl #any), A: (Y & Impl #any), B: (Box[Y] & Box[Impl val])",
      TK_VAL, TK_NONE},
    {"X, Y: (X & Impl #any), A: (Y & Impl #any), B: (Box[Y] & Box[Impl ref])",
      TK_NONE, TK_NONE},
    // No type is both a Box and a TB, so only the first choice is left.
    {"A: Impl #read, B: (Box[A] & (Box[Impl val] | TB[Impl ref]))", TK_VAL,
      TK_NONE},
    // `A` is a val in each choice, but `C` rules out all of them.
    {"A: Impl #read, K, B: (Pair[A, K] & (Pair[Impl val, U8] |\n"
      "    Pair[Impl val, U16])), C: (Box[K] & (Box[U32] | Box[U64]))", TK_NONE,
      TK_NONE},
    {"A: Impl #read, K, B: (Pair[A, K] & (Pair[Impl val, U8] |\n"
      "    Pair[Impl val, U16])), C: (Box[K] & (Box[U8] | Box[U64]))", TK_VAL,
      TK_NONE},
    // The target is ephemeral if `A` is in one of the choices that are left.
    {"A: Impl #any*, K, B: (StarPair[A, K] & (StarPair[Impl iso, U8] |\n"
      "    StarPair[Impl iso^, U16] | StarPair[Impl ref, U32])),\n"
      "    C: (Box[K] & (Box[U8] | Box[U16]))", TK_ISO, TK_EPHEMERAL},
    {"A: Impl #any*, K, B: (StarPair[A, K] & (StarPair[Impl iso, U8] |\n"
      "    StarPair[Impl iso^, U16] | StarPair[Impl ref, U32])),\n"
      "    C: (Box[K] & (Box[U8] | Box[U64]))", TK_ISO, TK_NONE},
    {"A: Impl #any*, K, B: (StarPair[A, K] & (StarPair[Impl trn, U8] |\n"
      "    StarPair[Impl trn^, U16] | StarPair[Impl ref, U32])),\n"
      "    C: (Box[K] & (Box[U8] | Box[U16]))", TK_TRN, TK_EPHEMERAL},
    // `A` needs a concrete type argument only because it's the same as `K`.
    {"A: Any #any*, K: Impl #any*, X: (Star[K] & Star[A]),\n"
      "    B: (Star[A!] & Star[Impl iso])", TK_ISO, TK_EPHEMERAL},
    {"A: Any #any*, K: Impl #any*, X: (Star[A] & Star[K]),\n"
      "    B: (Star[A!] & Star[Impl iso])", TK_ISO, TK_EPHEMERAL},
    // ponyc can't tell whether MaybeTwo is a GrowTwo. Without an answer, the
    // second choice has to stay.
    {"A: Impl #read, K: GrowTwo[U8] val, B: (Pair[A, K] &\n"
      "    (Pair[Impl val, IsTwo val] | Pair[Impl ref, MaybeTwo val]))",
      TK_NONE, TK_NONE}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.typeparams);
    std::string src = std::string(forced_typearg_preamble) +
      "class Gen[T]\n"
      "class Star[T: Any #any*]\n"
      "class StarPair[T: Any #any*, U]\n"
      "interface Make\n"
      "  new ref create()\n"
      "class W[G]\n"
      "interface GrowTwo[G]\n"
      "  fun g(): GrowTwo[W[G]]\n"
      "interface GrowThree[G]\n"
      "  fun g(): GrowThree[W[G]]\n"
      "class IsTwo is GrowTwo[U8]\n"
      "  fun g(): GrowTwo[W[U8]] => g()\n"
      "class MaybeTwo\n"
      "  fun g(): GrowThree[W[U8]] => g()\n"
      "primitive P\n"
      "  fun f[" + c.typeparams + "](a: A) => None\n";
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
    ast_t* type = type_of("a");
    ASSERT_NE((void*)NULL, type);
    ast_t* target = newref_target_type(type, NULL, &opt);
    EXPECT_EQ(c.cap, (target != NULL) ? type_cap(target) : TK_NONE);
    EXPECT_EQ(c.eph, (target != NULL) ? type_eph(target) : TK_NONE);
    ast_free_unattached(target);
  }

  // The branch never runs, but the declared constraints say that `A` is a val.
  TearDown();
  SetUp();
  TEST_COMPILE((std::string(forced_typearg_preamble) +
    "class Gen[T]\n"
    "primitive P\n"
    "  fun f[X: Impl #read, A: Gen[X] val](a: A) =>\n"
    "    iftype X <: Other val then\n"
    "      let never: A = a\n"
    "    end\n").c_str());
  ast_t* type = type_of("never");
  ASSERT_NE((void*)NULL, type);
  ast_t* target = newref_target_type(type, type, &opt);
  ASSERT_NE((void*)NULL, target);
  EXPECT_EQ(TK_VAL, type_cap(target));
  ast_free_unattached(target);
}

// A struct can't be in a union, so the branches have to recover to one type. A
// has to be the same as B, and the condition is about B.
TEST_F(RecoverTest, StructBranchesForATypeParameterThatIsTheSameAsAnother)
{
  struct { const char* method; bool recovers; } cases[] =
  {
    {"f[A: S #read, B: A](c: Bool, d: A): A =>\n"
      "    iftype B <: S val then\n"
      "      if c then S.create() else S.create_val() end else d end", true},
    {"f[A: S #read, B: A](c: Bool) =>\n"
      "    iftype B <: S val then\n"
      "      let x: A = if c then S.create() else S.create_val() end\n"
      "    end", true},
    {"f[A: S #read, B: A](c: Bool, t: Take[A]) =>\n"
      "    iftype B <: S val then\n"
      "      t(if c then S.create() else S.create_val() end) end", true},
    {"f[A: S #read, B: A](c: Bool, d: A, v: S val): A =>\n"
      "    iftype B <: S val then\n"
      "      try if c then S.create() else error end else v end else d end",
      true},

    // B doesn't have to be an S val, or has to be an S ref.
    {"f[A: S #read, B: A](c: Bool, d: A): A =>\n"
      "    if c then S.create() else S.create_val() end", false},
    {"f[A: S #read, B: A](c: Bool, d: A): A =>\n"
      "    iftype B <: S ref then\n"
      "      if c then S.create() else S.create_val() end else d end", false}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("struct S\n"
      "  new ref create() => None\n"
      "  new val create_val() => None\n"
      "interface Take[R]\n"
      "  fun box apply(r: R)\n"
      "primitive P\n"
      "  fun ") + c.method + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.recovers)
      TEST_COMPILE(src.c_str());
    else
      TEST_ERRORS_1(src.c_str(), "a struct can't be a member of a union type");
  }
}

// The new object is a G[D], and the target is a G[Impl val]. They are the same,
// because D has to be an Impl val.
TEST_F(RecoverTest, RecoveredTypeFitsByTheConstraints)
{
  const char* result = "function body isn't the result type";
  const char* assign = "right side must be a subtype of left side";
  const char* member = "a struct can't be a member of a union type";

  // The errors are the ones if D has to be an Impl ref. The viewpoint is a ref
  // then, and only create_val doesn't fit.
  struct { const char* body; const char* in_class; const char* in_struct; }
    cases[] =
  {
    {"G[D].create()", NULL, NULL},
    {"if c then G[D].create() else G[D].create_val() end", result, member},
    {"if c then G[D].create() else G[D].create() end", NULL, NULL},
    {"let z: D->G[D] ref = G[D].create(); z", NULL, NULL},
    {"var z: D->G[D] ref = G[D].create(); z = G[D].create_val(); z", assign,
      assign},
    {"let h = Hold[D](G[D].create()); h.g = G[D].create_val(); h.g", assign,
      assign},
    {"let h = Hold[D](G[D].create()); h.g = G[D].create(); h.g", NULL, NULL},
    {"P.take[D](G[D].create())", NULL, NULL},
    {"P.take[D](G[D].create_val())", "argument not assignable to parameter",
      "argument not assignable to parameter"}
  };

  for(const char* type : {"struct", "class"})
  {
    for(const auto& c : cases)
    {
      for(const char* cap : {"val", "ref"})
      {
        std::string src = std::string(type) + " G[T: Any #any]\n"
          "  new ref create() => None\n"
          "  new val create_val() => None\n"
          "class Impl\n"
          "  new ref create() => None\n"
          "class Box[T: Any #any]\n"
          "class Hold[D: Impl #read]\n"
          "  var g: D->G[D] ref\n"
          "  new create(g': D->G[D] ref) => g = g'\n"
          "primitive P\n"
          "  fun take[D: Impl #read](x: D->G[D] ref): D->G[D] ref => x\n"
          "  fun f[D: Impl #read, B: Box[D]](c: Bool): D->G[D] ref ? =>\n"
          "    iftype B <: Box[Impl " + cap + "] then\n"
          "      " + c.body + "\n"
          "    else error end\n"
          "actor Main\n"
          "  new create(env: Env) =>\n"
          "    try P.f[Impl " + cap + ", Box[Impl " + cap + "]](true)? end\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        const char* error = NULL;

        if(strcmp(cap, "ref") == 0)
          error = (strcmp(type, "class") == 0) ? c.in_class : c.in_struct;

        if(error == NULL)
          TEST_COMPILE(src.c_str());
        else
          TEST_ERRORS_1(src.c_str(), error);
      }
    }
  }
}

// A has to be an Impl val. The constraint of D decides whether C has to be the
// same type.
TEST_F(RecoverTest, NewObjectForAnotherTypeParameterThatHasToBeTheSame)
{
  struct { const char* d; const char* c; bool fits; } cases[] =
  {
    {"(Box[C] & Box[Impl val])", "Impl val", true},
    {"(Box[C] & Box[Foo val])", "Foo val", false},
    {"Box[C]", "Impl val", false}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("interface Make\n"
      "  new ref create()\n"
      "class Impl is Make\n"
      "  new ref create() => None\n"
      "class Foo is Make\n"
      "  new ref create() => None\n"
      "class Box[T: Any #any]\n"
      "primitive P\n"
      "  fun f[A: Make #read, B: (Box[A] & Box[Impl val]),\n"
      "    C: Make #read, D: ") + c.d + "](): C\n"
      "  =>\n"
      "    A.create()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[Impl val, Box[Impl val], " + c.c + ", Box[" + c.c + "]]()\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.fits)
      TEST_COMPILE(src.c_str());
    else
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

// What a type parameter has to be also decides what a viewpoint through it is.
TEST_F(RecoverTest, ViewpointTargetFromConstraintsTogether)
{
  struct { const char* method; bool recovers; } cases[] =
  {
    // D has to be an Impl val.
    {"f[D: Impl #read, B: (Box[D] & Box[Impl val])](): D->Impl ref => Impl",
      true},
    {"f[D: Impl #read, E: D, B: (Box[E] & Box[Impl val])](): E->Impl ref =>\n"
      "    Impl", true},
    {"f[D: Impl #read, B: Box[D]]() =>\n"
      "    iftype B <: Box[Impl val] then let x: D->Impl ref = Impl end", true},
    {"f[D: Impl #read, K, B: (Pair[D, K] & (Pair[Impl val, U8] |\n"
      "    Pair[Impl ref, U16])), C: (Box[K] & (Box[U8] | Box[U32]))]():\n"
      "    D->Impl ref => Impl", true},
    {"f[D: Impl #read, B: (Box[D] & Box[Impl val])](c: Bool, v: Impl val):\n"
      "    D->Impl ref => if c then Impl else v end", true},

    // The type argument of take is inferred.
    {"f[D: Impl #read, B: (Box[D] & Box[Impl val])](d: D) => take(d, Impl)",
      true},

    // The viewpoint is an Impl val or an Impl box.
    {"f[D: Impl #read, B: (Box[D] & (Box[Impl val] | Box[Impl box]))]():\n"
      "    D->Impl ref => Impl", false},
    {"f[D: Impl #read, B: Box[D]](): D->Impl ref => Impl", false}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("class Impl\n"
      "  new ref create() => None\n"
      "class Box[T]\n"
      "class Pair[T, U]\n"
      "primitive P\n"
      "  fun take[T: Impl #read](a: T, b: T->Impl ref) => None\n"
      "  fun ") + c.method + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.recovers)
      TEST_COMPILE(src.c_str());
    else
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

// Each of the unions in `B1`, `B2` and so on has two choices that say nothing
// about `A`. With 4 of them, the compiler goes through all the combinations.
// With 8 of them, there are more combinations than its limit, so it doesn't
// find that `A` is a val.
TEST_F(RecoverTest, IndependentConstraintChoices)
{
  for(int count : {4, 8})
  {
    SCOPED_TRACE(count);
    std::string src = std::string(forced_typearg_preamble) +
      "primitive P\n"
      "  fun f[A: Impl #read, L, M";

    for(int i = 1; i <= count; i++)
    {
      std::string n = std::to_string(i);
      src += ",\n    K" + n + ", B" + n + ": (Pair[K" + n +
        ", L] & (Pair[U8, L] | Pair[U16, L]))";
    }

    src +=
      ",\n    C: (Pair[Pair[A, M], L] & (Pair[Pair[Impl val, U8], L] |\n"
      "      Pair[Pair[Impl ref, U16], L])),\n"
      "    D: (Box[M] & (Box[U8] | Box[U32]))](): A\n"
      "  =>\n"
      "    A.create()\n";
    TearDown();
    SetUp();

    if(count == 4)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(),
          "can't determine whether this constructor call recovers");
    }
  }
}

// The union for `K` has more members than the compiler looks at, but `A` is a
// val whatever `K` is.
TEST_F(RecoverTest, TooManyConstraintChoicesThatDontMatter)
{
  std::string src = forced_typearg_preamble;
  std::string members;

  for(int i = 1; i <= 65; i++)
  {
    std::string n = std::to_string(i);
    src += "class T" + n + "\n";
    members += std::string((i > 1) ? " | " : "") + "Pair[T" + n +
      ", Impl val]";
  }

  src +=
    "primitive P\n"
    "  fun f[D: Impl #read, K, A: D, B: (Box[D] & Box[Impl val]),\n"
    "    C: (Pair[K, D] & (" + members + "))](): A =>\n"
    "    A.create()\n";
  TEST_COMPILE(src.c_str());
}

// The first member of each union makes the type for the one before it larger,
// by a factor that is the number of times that it has the next type parameter.
// The compiler has to stop before it runs out of memory.
TEST_F(RecoverTest, ConstraintChoicesThatGrow)
{
  struct { int count; int factor; bool fixed; const char* err; } cases[] = {
    // Nothing fixes the capability of `A`.
    {24, 2, false, "function body isn't the result type"},
    // `C` and `D` make `A` a val, but the compiler stops before it knows that.
    {6, 16, true, "can't determine whether this constructor call recovers"}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.count);
    std::string src = std::string(forced_typearg_preamble) +
      "primitive P\n"
      "  fun f[A: Impl #read, Z: Box[Pair[A, K1]]";

    for(int i = 1; i <= c.count; i++)
    {
      std::string k = "K" + std::to_string(i);
      std::string next = "K" + std::to_string(i + 1);
      std::string large = next;

      for(int n = 1; n < c.factor; n *= 2)
        large = "Pair[" + large + ", " + large + "]";

      src += ",\n    " + k + ", B" + std::to_string(i) + ": (Box[" + k +
        "] & (Box[" + large + "] | Box[Pair[" + next + ", U8]]))";
    }

    src += ",\n    K" + std::to_string(c.count + 1);

    if(c.fixed)
      src += ",\n    M, C: (Pair[A, M] & (Pair[Impl val, U8] |\n"
        "      Pair[Impl ref, U16])), D: (Box[M] & (Box[U8] | Box[U32]))";

    src += "](): A =>\n    A.create()\n";
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), c.err);
  }
}

// Each alias has the one before it twice, so the two types have 2^16 parts.
// They are the same type, but the names of the aliases differ.
TEST_F(RecoverTest, ForcedTypeArgumentsInAliasesThatGrow)
{
  std::string src = std::string(forced_typearg_preamble) +
    "type T0[X] is Box[X]\n"
    "type V0[X] is Box[X]\n";

  for(int i = 1; i <= 16; i++)
  {
    std::string n = std::to_string(i);
    std::string prev = std::to_string(i - 1);
    src += "type T" + n + "[X] is Pair[T" + prev + "[X], T" + prev + "[X]]\n"
      "type V" + n + "[X] is Pair[V" + prev + "[X], V" + prev + "[X]]\n";
  }

  src +=
    "primitive P\n"
    "  fun f[D: Impl #read, A: D, K: Any #any,\n"
    "    B: (Pair[T16[K], D] & Pair[V16[K], Impl val])](): A =>\n"
    "    A.create()\n";
  TEST_COMPILE(src.c_str());
}

// Each alias nests twice as deep as the one before it. A depth of 2^10 is more
// than the compiler compares here.
TEST_F(RecoverTest, ForcedTypeArgumentsInDeepAliases)
{
  for(int count : {3, 10})
  {
    SCOPED_TRACE(count);
    std::string src = std::string(forced_typearg_preamble) +
      "type T0[X] is Box[X]\n"
      "type V0[X] is Box[X]\n";

    for(int i = 1; i <= count; i++)
    {
      std::string n = std::to_string(i);
      std::string prev = std::to_string(i - 1);
      src += "type T" + n + "[X] is T" + prev + "[T" + prev + "[X]]\n"
        "type V" + n + "[X] is V" + prev + "[V" + prev + "[X]]\n";
    }

    std::string n = std::to_string(count);
    src +=
      "primitive P\n"
      "  fun f[D: Impl #read, A: D, K: Any #any,\n"
      "    B: (Pair[T" + n + "[K], D] &\n"
      "    Pair[V" + n + "[K], Impl val])](): A =>\n"
      "    A.create()\n";
    TearDown();
    SetUp();

    if(count == 3)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(),
          "can't determine whether this constructor call recovers");
    }
  }
}

TEST_F(RecoverTest, CantAutoRecover_UnsatisfiableAndUndecidedViewpointOrigins)
{
  struct unsat_case_t
  {
    const char* src;
    const char* err;
  };

  const unsat_case_t cases[] = {
    {
      "class W[A]\n"
      "interface GrowTwo[A]\n"
      "  fun f(): GrowTwo[W[A]]\n"
      "interface GrowThree[A]\n"
      "  fun f(): GrowThree[W[A]]\n"
      "class Impl\n"
      "  fun f(): GrowThree[W[U8]] => f()\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "primitive P\n"
      "  fun box g[A: (Impl ref & GrowTwo[U8] ref),\n"
      "    B: (A & Impl ref)](): B->Foo iso^ => Foo\n",
      "function body isn't the result type"
    },
    {
      "class Key\n"
      "class Boxed\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "type BadLam is {[U: (Key val & Boxed val)](): U->Foo ref} val\n"
      "primitive P\n"
      "  fun f(): (BadLam | Any val) => Foo\n",
      "function body isn't the result type"
    },
    {
      "class W[A]\n"
      "interface GrowTwo[A]\n"
      "  fun f(): GrowTwo[W[A]]\n"
      "interface GrowThree[A]\n"
      "  fun f(): GrowThree[W[A]]\n"
      "class Impl\n"
      "  fun f(): GrowThree[W[U8]] => f()\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "primitive P\n"
      "  fun f[A: (Impl val & GrowTwo[U8] val),\n"
      "    B: (A & Impl val)](): B->Foo ref => Foo\n",
      "function body isn't the result type"
    },
    {
      "class W[A]\n"
      "interface GrowTwo[A]\n"
      "  fun f(): GrowTwo[W[A]]\n"
      "interface GrowThree[A]\n"
      "  fun f(): GrowThree[W[A]]\n"
      "class Impl\n"
      "  fun f(): GrowThree[W[U8]] => f()\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "primitive P\n"
      "  fun f[A: (Impl #read & GrowTwo[U8] #read),\n"
      "    B: (A & Impl #read)](): B->Foo val => Foo\n",
      "function body isn't the result type"
    },
    {
      "class W[A]\n"
      "interface GrowTwo[A]\n"
      "  fun f(): GrowTwo[W[A]]\n"
      "interface GrowThree[A]\n"
      "  fun f(): GrowThree[W[A]]\n"
      "class Impl\n"
      "  fun f(): GrowThree[W[U8]] => f()\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "primitive P\n"
      "  fun f[A: (Impl val & GrowTwo[U8] val), B: (A & Impl val)](\n"
      "    cond: Bool, b_foo: B->Foo ref, any_v: Any val)\n"
      "  =>\n"
      "    var x = if cond then b_foo else any_v end\n"
      "    x = Foo\n",
      "right side must be a subtype of left side"
    },
    {
      "class Key\n"
      "class Boxed\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "class A1[U: (Key val & Boxed val)]\n"
      "  fun take(x: U->Any ref) => None\n"
      "class B1\n"
      "  fun take(x: Foo val) => None\n"
      "primitive P\n"
      "  fun bad[U: (Key val & Boxed val)](r: (A1[U] | B1)) => r.take(Foo)\n",
      "argument not assignable to parameter"
    },
    {
      "class Key\n"
      "class Boxed\n"
      "trait T1\n"
      "trait T2\n"
      "class Box[X]\n"
      "class A1[U: (Key val & Boxed val)]\n"
      "  fun eq(x: (Box[U->T1 ref] val | None)): Bool => false\n"
      "class A2[V: (Key val & Boxed val)]\n"
      "  fun eq(x: (Box[V->T1 ref] val | None)): Bool => false\n"
      "class B1\n"
      "  fun eq(x: (Box[T1 val] val | Box[T2 val] val)): Bool => false\n"
      "primitive P\n"
      "  fun bad[U: (Key val & Boxed val), V: (Key val & Boxed val)](\n"
      "    r: (B1 | A1[U] | A2[V]), f: Box[T1 val] val)\n"
      "  =>\n"
      "    match f\n"
      "    | (r) => None\n"
      "    end\n",
      "take types that can't be combined into one type"
    },
    {
      "class Key\n"
      "class Boxed\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "trait I1[X]\n"
      "  fun get(): X\n"
      "class C1[U: (Key val & Boxed val)] is I1[Foo val]\n"
      "  fun get(): U->Foo ref => get()\n"
      "primitive P\n"
      "  fun bad[U: (Key val & Boxed val), X: Any #any,\n"
      "    R: (I1[X] box & C1[U] box)](r: R)\n"
      "  =>\n"
      "    r.get()\n",
      "the 'get' methods return types that can't be combined into one type"
    },
    {
      "class Key\n"
      "class Boxed\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "trait I1[X]\n"
      "  fun get(): X\n"
      "class C1[U: (Key val & Boxed val)] is I1[Foo val]\n"
      "  fun get(): U->Foo ref => get()\n"
      "primitive P\n"
      "  fun bad[U: (Key val & Boxed val), X: Any #any,\n"
      "    R: (C1[U] box & I1[X] box)](r: R)\n"
      "  =>\n"
      "    r.get()\n",
      "the 'get' methods return types that can't be combined into one type"
    },
    {
      "class Key\n"
      "  let f: Foo ref = Foo\n"
      "class Boxed\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "primitive P\n"
      "  fun f[U: (Key #any & Boxed #any)](u: U) =>\n"
      "    let x =\n"
      "      iftype U <: Key val then\n"
      "        u.f\n"
      "      else\n"
      "        None\n"
      "      end\n",
      "its type is valid only where the iftype's condition holds"
    },
    {
      "class Key\n"
      "class Boxed\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "class A1[U: (Key ref & Boxed ref)]\n"
      "  fun take(x: U->Foo ref) => None\n"
      "class B1\n"
      "  fun take(x: Foo iso) => None\n"
      "primitive P\n"
      "  fun f[U: (Key ref & Boxed ref)](r: (A1[U] | B1)) =>\n"
      "    r.take(Foo)\n",
      "argument not assignable to parameter"
    },
    {
      "class Key\n"
      "  let f: Foo ref = Foo\n"
      "class Boxed\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "primitive P\n"
      "  fun f[U: (Key #any & Boxed #any)](u: U) =>\n"
      "    let x =\n"
      "      iftype U <: (Key iso | Key ref) then\n"
      "        let y = (consume u).f\n"
      "        y\n"
      "      else\n"
      "        None\n"
      "      end\n",
      "its type is valid only where the iftype's condition holds"
    },
    {
      "class W[X]\n"
      "interface GrowTwo[X]\n"
      "  fun f(): GrowTwo[W[X]]\n"
      "interface GrowThree[X]\n"
      "  fun f(): GrowThree[W[X]]\n"
      "class Impl\n"
      "  fun f(): GrowThree[W[U8]] => f()\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "primitive P\n"
      "  fun f[A: (Impl val & GrowTwo[U8] val), B: (A & Impl val),\n"
      "    R: Foo #any](): B->R val =>\n"
      "    Foo\n",
      "can't determine whether this constructor call recovers: "
      "a check of its types stopped before it decided"
    },
    {
      "trait IOk\n"
      "class Key is IOk\n"
      "interface IBad1\n"
      "  fun m(): U8\n"
      "interface IBad2\n"
      "  fun m(): String\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "type DeepIsectLam[A, B: Any #read] is\n"
      "  {[M: (B & Key #read)](): (M->Foo ref, A)} val\n"
      "primitive P\n"
      "  fun bad():\n"
      "    (DeepIsectLam[DeepIsectLam[DeepIsectLam[\n"
      "      DeepIsectLam[U8, (IBad1 val & IBad2 val)], IOk val],\n"
      "      IOk val], IOk val] | Any val)\n"
      "  =>\n"
      "    Foo\n",
      "function body isn't the result type"
    }
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();

    TEST_ERRORS_1(c.src, c.err);
  }
}

TEST_F(RecoverTest, CanAutoRecover_SatisfiableNonSimpleViewpointOrigins)
{
  const char* src =
    "trait TB\n"
    "class A is TB\n"
    "  let f: Foo ref = Foo\n"
    "class Key\n"
    "class Boxed\n"
    "class Box[X]\n"
    "  var f: U8 = 0\n"
    "class BoxTr is TB\n"
    "  var f: U8 = 0\n"
    "class Foo\n"
    "  var v: U8 = 0\n"
    "  new ref create() => None\n"
    "type AliasView[X: A #read] is X->Foo ref\n"
    "type Through[L: Any #read] is L->Foo iso^\n"
    "type ThroughRef[L: Any #read] is L->Foo ref\n"
    "type Both[X] is (X | Box[X])\n"
    "type WrapFoo[L: Any #read] is L->Foo ref\n"
    "type NomView[X] is WrapFoo[Box[X] val]\n"
    "type ValView[X: A #read] is (X->Foo val | Any val)\n"
    "type ValView2[X: A val] is (X->Foo ref | Any val)\n"
    "type InnerFwd[X: TB #read] is X->Foo val\n"
    "type OuterFwd[Y: TB #read] is (InnerFwd[Y] | Any val)\n"
    "type GenericLamSat[X: A #read] is {[U: X](): U->Foo ref} val\n"
    "type AliasLamSat[X: A val] is {[V: X](): V->Foo ref} val\n"
    "type ViewBox[X: Any #read] is X->BoxTr ref\n"
    "type ViewLeftSat[L: Any #read] is L->Foo ref\n"
    "class A1[T: (A val & TB val)]\n"
    "  fun take(x: T->Any ref) => None\n"
    "class B1\n"
    "  fun take(x: Foo val) => None\n"
    "class A2[T: (A val & TB val)]\n"
    "  fun take(x: T->Foo ref) => None\n"
    "class B2\n"
    "  fun take(x: Foo val) => None\n"
    "class A3[T: (A ref & TB ref)]\n"
    "  fun take(x: T->Foo ref) => None\n"
    "class B3\n"
    "  fun take(x: Foo iso) => None\n"
    "trait I1[T: (A val & TB val)]\n"
    "  fun take(x: T->Foo ref)\n"
    "trait I2\n"
    "  fun take(x: Foo val)\n"
    "trait IGet[X]\n"
    "  fun get(): X\n"
    "class CGet[T: (A val & TB val)] is IGet[Foo val]\n"
    "  fun get(): T->Foo ref => Foo\n"
    "trait IGetAny[T: (A val & TB val)]\n"
    "  fun get(): T->Any ref\n"
    "trait IGetFoo\n"
    "  fun get(): Foo val\n"
    "trait EqT1\n"
    "trait EqT2\n"
    "class Eq1[T: (A val & TB val)]\n"
    "  fun eq(x: (Box[T->EqT1 ref] val | None)): Bool => false\n"
    "class Eq2\n"
    "  fun eq(x: (Box[EqT1 val] val | Box[EqT2 val] val)): Bool => false\n"
    "class Eq3[S: (A val & TB val)]\n"
    "  fun eq(x: (Box[S->EqT1 ref] val | None)): Bool => false\n"
    "class WithThis\n"
    "  fun box f[T: (A val & TB val)](): this->(T->Foo ref) => Foo\n"
    "primitive P\n"
    "  fun f_simple_ref[T: A ref](): T->Foo iso^ => Foo\n"
    "  fun f_simple_val[T: A val](): T->Foo ref => Foo\n"
    "  fun f_simple_read[T: A #read](): T->Foo val => Foo\n"
    "  fun f_isect_ref[T: (A ref & TB ref)](): T->Foo iso^ => Foo\n"
    "  fun f_through_ref[T: (A ref & TB ref)]():\n"
    "    Through[T->Boxed ref] => Foo\n"
    "  fun f_through_tp[T: (A ref & TB ref), V: Boxed ref]():\n"
    "    Through[T->V] => Foo\n"
    "  fun f_through_arrow[T: (A val & TB val)]():\n"
    "    ThroughRef[T->Boxed val] => Foo\n"
    "  fun f_isect_val[T: (A val & TB val)](): T->Foo ref => Foo\n"
    "  fun f_isect_read[T: (A #read & TB #read)](): T->Foo val => Foo\n"
    "  fun f_alias_union[T: (A val & TB val)]():\n"
    "    ((AliasView[T], U8) | Any val) => Foo\n"
    "  fun f_val_view[T: (A #read & TB #read)](): ValView[T] => Foo\n"
    "  fun f_val_view2[T: (A val & TB val)](): ValView2[T] => Foo\n"
    "  fun f_fwd_alias[T: (A val & TB val)](): OuterFwd[T] => Foo\n"
    "  fun f_generic_lam_sat[T: (A val & TB val)]():\n"
    "    (GenericLamSat[T] | Any val) => Foo\n"
    "  fun f_alias_lam_sat[T: (A val & TB val)]():\n"
    "    (AliasLamSat[T] | Any val) => Foo\n"
    "  fun f_nom_view_isect[U: (Key val & Boxed val)](\n"
    "    x: ((NomView[U] | Any val) & TB val))\n"
    "  =>\n"
    "    None\n"
    "  fun f_nom_view_recover[U: (Key val & Boxed val)]():\n"
    "    (NomView[U] | Foo val) => Foo\n"
    "  fun f_union_recv1[T: (A val & TB val)](r: (A1[T] | B1)) =>\n"
    "    r.take(Foo)\n"
    "  fun f_union_recv2[T: (A val & TB val)](r: (A2[T] | B2)) =>\n"
    "    r.take(Foo)\n"
    "  fun f_union_recv3[T: (A ref & TB ref)](r: (A3[T] | B3)) =>\n"
    "    r.take(Foo)\n"
    "  fun f_isect_recv[T: (A val & TB val)](r: (I1[T] & I2)) =>\n"
    "    r.take(Foo)\n"
    "  fun f_isect_get_any[T: (A val & TB val)](r: (IGetAny[T] & IGetFoo)) =>\n"
    "    var x = r.get()\n"
    "    x = Foo\n"
    "  fun f_match_eq[T: (A val & TB val), S: (A val & TB val)](\n"
    "    r: (Eq2 | Eq1[T] | Eq3[S]), f: Box[EqT1 val] val)\n"
    "  =>\n"
    "    match f\n"
    "    | (r) => None\n"
    "    end\n"
    "  fun f_isect_branches[T: (A val & TB val), X: Any #any,\n"
    "    R: (IGet[X] box & CGet[T] box)](r: R): X\n"
    "  =>\n"
    "    r.get()\n"
    "  fun f_isect_branches_rev[T: (A val & TB val), X: Any #any,\n"
    "    R: (CGet[T] box & IGet[X] box)](r: R): X\n"
    "  =>\n"
    "    r.get()\n"
    "  fun f_settle_sat[T: (A iso & TB iso), X: Any #any](\n"
    "    p: T^->(Foo ref, X), any_v: Any val)\n"
    "  =>\n"
    "    var x =\n"
    "      iftype X <: (Foo ref | Foo val) then\n"
    "        p._1\n"
    "      else\n"
    "        any_v\n"
    "      end\n"
    "    x = Foo\n"
    "  fun f_guarded_obj_alias[T: BoxTr ref]() =>\n"
    "    iftype T <: TB ref then\n"
    "      object\n"
    "        fun h(b: ViewBox[T]) => b.f = 1\n"
    "      end\n"
    "    end\n"
    "  fun f_direct_union[T: (A val & TB val)]():\n"
    "    (T->Foo ref | Any val) => Foo\n"
    "  fun f_synth_union[T: (A val & TB val)](\n"
    "    cond: Bool, t_foo: T->Foo ref, any_v: Any val)\n"
    "  =>\n"
    "    var x = if cond then t_foo else any_v end\n"
    "    x = Foo\n"
    "  fun f_param_nom[X, T: Box[X] ref](): T->Foo iso^ => Foo\n"
    "  fun f_nested_box_val[T: (A val & TB val)]():\n"
    "    box->(T->Foo ref) => Foo\n"
    "  fun f_nested_trn_ref[T: (A ref & TB ref)]():\n"
    "    trn->(T->Foo ref) => Foo\n"
    "  fun f_nested_val_ref[T: (A ref & TB ref)]():\n"
    "    val->(T->Foo ref) => Foo\n"
    "  fun f_deep_branching_alias(\n"
    "    x: (Both[Both[Both[Both[Both[Both[Both[Both[Both[Both[Both[Both[\n"
    "      Both[Both[Both[Both[Both[Both[Both[Both[Both[Both[Both[Both[\n"
    "      Foo]]]]]]]]]]]]]]]]]]]]]]]] | Any val))\n"
    "  =>\n"
    "    None\n"
    "  fun f_iftype_ref[T: (A ref & TB ref), X](x: T->Foo ref) =>\n"
    "    iftype X <: U8 then\n"
    "      let y: T->Foo ref = x\n"
    "      y.v = 1\n"
    "    end\n"
    "  fun f_guarded_ref[T: (A ref & TB ref), X](x: T->Foo ref) =>\n"
    "    x.v = 1\n"
    "  fun f_guarded_ref[T: (A ref & TB ref), X](x: T->Foo ref)\n"
    "    iftype X <: U8\n"
    "  =>\n"
    "    x.v = 2\n"
    "  fun f_guarded_param[X, T: Box[X] ref](x: T->Foo ref) =>\n"
    "    x.v = 1\n"
    "  fun f_guarded_param[X, T: Box[X] ref](x: T->Foo ref)\n"
    "    iftype X <: U8\n"
    "  =>\n"
    "    x.v = 2\n"
    "  fun f_eph_tuple[T: (A iso & TB iso)](p: T^->(Foo ref, Foo ref)):\n"
    "    Foo val =>\n"
    "    let x: Foo val = p._1\n"
    "    x\n"
    "  fun f_leave_fix_sat[T: (A #any & TB #any)](t: T) =>\n"
    "    let x =\n"
    "      iftype T <: A val then\n"
    "        t.f\n"
    "      else\n"
    "        None\n"
    "      end\n"
    "    let check: (Foo val | None) = x\n"
    "  fun f_union_left_sat[T: (A val & TB val)]():\n"
    "    ViewLeftSat[(T->A val | T->A val)]\n"
    "  =>\n"
    "    Foo\n"
    "  fun f_isect_left_sat[T: (A val & TB val)](\n"
    "    x: (T->ILeft1 ref & ILeft2 val))\n"
    "  =>\n"
    "    var y = x.get()\n"
    "    y = Foo\n"
    "trait ILeft1\n"
    "  fun box get(): this->Foo ref\n"
    "trait ILeft2\n";

  TEST_COMPILE(src);
}

TEST_F(RecoverTest, EphemeralTupleUnsatOriginNotCompacted)
{
  const char* src =
    "class Key\n"
    "class Boxed\n"
    "trait TB\n"
    "class A is TB\n"
    "  let f: Foo ref = Foo\n"
    "class W[X]\n"
    "interface GrowTwo[X]\n"
    "  fun f(): GrowTwo[W[X]]\n"
    "interface GrowThree[X]\n"
    "  fun f(): GrowThree[W[X]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun bad_iso[U: (Key iso & Boxed iso)](u_iso: U^->(Foo ref, Foo ref))\n"
    "  =>\n"
    "    None\n"
    "  fun bad_trn[U: (Key trn & Boxed trn)](u_trn: U^->(Foo ref, Foo ref))\n"
    "  =>\n"
    "    None\n"
    "  fun bad_indet[X: (Impl iso & GrowTwo[U8] iso), Y: (X & Impl iso)](\n"
    "    u_indet: Y^->(Foo ref, Foo ref))\n"
    "  =>\n"
    "    None\n"
    "  fun good[T: (A iso & TB iso)](t: T^->(Foo ref, Foo ref)) => None\n";

  TEST_COMPILE(src);

  for(const char* name : {"u_iso", "u_trn", "u_indet"})
  {
    SCOPED_TRACE(name);
    ast_t* u_type = type_of(name);
    ASSERT_ID(TK_TUPLETYPE, u_type);
    ast_t* u0 = ast_child(u_type);
    ast_t* u1 = ast_sibling(u0);
    ASSERT_ID(TK_ARROW, u0);
    ASSERT_ID(TK_ARROW, u1);
    ast_t* u_target = newref_target_type(u0, u0, &opt);
    EXPECT_EQ((void*)NULL, u_target);
    ast_free_unattached(u_target);
  }

  ast_t* t_type = type_of("t");
  ASSERT_ID(TK_TUPLETYPE, t_type);
  ast_t* t0 = ast_child(t_type);
  ast_t* t1 = ast_sibling(t0);
  ASSERT_ID(TK_NOMINAL, t0);
  ASSERT_EQ(TK_VAL, type_cap(t0));
  ASSERT_ID(TK_NOMINAL, t1);
  ASSERT_EQ(TK_VAL, type_cap(t1));
  ast_t* t_target = newref_target_type(t0, t0, &opt);
  ASSERT_NE((void*)NULL, t_target);
  ASSERT_ID(TK_NOMINAL, t_target);
  ASSERT_EQ(TK_VAL, type_cap(t_target));
  ast_free_unattached(t_target);
}

TEST_F(RecoverTest, DeclarationOrderProvidesArrowReReduced)
{
  // P is declared before Sub so Sub's provides clause must reduce first.
  const char* ok_src =
    "trait TB\n"
    "class A is TB\n"
    "  let f: Foo ref = Foo\n"
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "trait Base[X, Y]\n"
    "primitive P\n"
    "  fun check(s: Sub[A ref, U8] val): Base[Foo val, U8] val => s\n"
    "  fun recover_it[T: (A ref & TB ref),\n"
    "    U: (Key #read & Boxed #read)]():\n"
    "    (Sub[T, U->Key ref] iso^ | Base[Foo val, U->Key ref] val)\n"
    "  =>\n"
    "    BaseImpl[Foo val, U->Key ref]\n"
    "class BaseImpl[X, Y] is Base[X, Y]\n"
    "  new ref create() => None\n"
    "class Sub[T: (A ref & TB ref), Y] is Base[T->Foo val, Y]\n"
    "  new ref create() => None\n";

  TEST_COMPILE(ok_src);

  const char* bad_src =
    "trait TB\n"
    "class A is TB\n"
    "  let f: Foo ref = Foo\n"
    "class Foo\n"
    "class Bad[X: U8]\n"
    "trait Base[Y]\n"
    "type Wrap[L: Any #read] is L->Foo ref\n"
    "class Sub[T: (A #read & TB #read)] is Base[Wrap[T->Bad[String] ref]]\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(bad_src, "type argument is outside its constraint");
}

// No type arguments fit where the value is, so there is no value. Then it fits
// any target, whether or not the constructor call could be recovered.
TEST_F(RecoverTest, ValueWithNoTypeArgumentsFitsAnyTarget)
{
  const char* const cases[] = {
    "class Impl\n"
    "  new ref create() => None\n"
    "class Box[T]\n"
    "primitive P\n"
    "  fun f[A: Impl #read, B: (Box[A] & Box[Any val])](): A =>\n"
    "    A.create()\n",

    "interface Make\n"
    "  new ref create()\n"
    "class Box[T]\n"
    "primitive P\n"
    "  fun f[A: Make #read, B: (Box[A] & Box[Make val])](): A =>\n"
    "    A.create()\n",

    "class Impl\n"
    "  new ref create() => None\n"
    "class Box[T]\n"
    "class Pair[T, U]\n"
    "primitive P\n"
    "  fun f[A: Impl #read, K, B: (Pair[A, K] &\n"
    "    (Pair[Impl val, U8] | Pair[Impl val, U16])),\n"
    "    C: (Box[K] & (Box[U32] | Box[U64]))](): A =>\n"
    "    A.create()\n",

    "class Key\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasTP[X: Key #read, T: Foo val] is (X->Foo ref | T)\n"
    "class G[A: Key #any, B: (A & Key val), T: Foo val]\n"
    "  fun f(y: (AliasTP[B, T] | Foo val)): (AliasTP[B, T] | Foo val) =>\n"
    "    iftype A <: Key iso then Foo else y end\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "primitive P\n"
    "  fun f[A: (Key iso | Boxed val), B: (A & Key val)](): AliasView[B] =>\n"
    "    Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasVal[X: Key #read] is X->Foo val\n"
    "primitive P\n"
    "  fun f[A: (Key iso | Boxed val), B: (A & Key #read)](): AliasVal[B] =>\n"
    "    Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](): AliasView[U] => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasVal[X: Key #read] is X->Foo val\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)](): AliasVal[U] => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[A: (Key iso | Boxed #read), B: (A & Key #read)](y: B->Foo ref):\n"
    "    B->Foo ref\n"
    "  =>\n"
    "    iftype B <: Key val then Foo else y end\n",

    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Undecided is (Impl val & GrowTwo[U8] val)\n"
    "type AliasView[X: Impl #read] is X->Foo ref\n"
    "class G[A: Undecided, B: (A & Impl val)]\n"
    "  fun f(y: AliasView[B]): AliasView[B] =>\n"
    "    iftype A <: Impl iso then Foo else y end\n",

    "class Key\n"
    "class Boxed\n"
    "class GenFoo[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[A: (Key #any & Boxed #any), U: (A & (Key trn | Key ref))]():\n"
    "    U->GenFoo[U] iso^\n"
    "  =>\n"
    "    GenFoo[U]\n",

    "class Key\n"
    "class Boxed\n"
    "class GenFoo[X]\n"
    "  new ref create() => None\n"
    "type Id[X: Any #any*] is X\n"
    "primitive P\n"
    "  fun f[A: (Key #any & Boxed #any), U: (A & (Key trn | Key ref))]():\n"
    "    Id[U->GenFoo[U] iso^]\n"
    "  =>\n"
    "    GenFoo[U]\n",

    "class Key\n"
    "class Boxed\n"
    "trait SuperI[X]\n"
    "trait SubI is SuperI[Key val]\n"
    "class Foo is SubI\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (SubI val & SuperI[U->Key ref] val)\n"
    "  =>\n"
    "    Foo\n",

    "class Key\n"
    "class Boxed\n"
    "trait SuperI[X]\n"
    "trait SubI is SuperI[Key val]\n"
    "class Foo is SubI\n"
    "  new ref create() => None\n"
    "type Id[X] is X\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    Id[(SubI val & SuperI[U->Key ref] val)]\n"
    "  =>\n"
    "    Foo\n",

    "class Key\n"
    "class Boxed\n"
    "trait SuperI[X]\n"
    "trait SubI is SuperI[Key val]\n"
    "class Foo is SubI\n"
    "  new ref create() => None\n"
    "type CompactedSuper[X: Key #read] is SuperI[X->Key ref] val\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)]():\n"
    "    (SubI val & CompactedSuper[U])\n"
    "  =>\n"
    "    Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class GenFoo[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (GenFoo[U->Key ref] val | GenFoo[Key val] iso^)\n"
    "  =>\n"
    "    GenFoo[Key val]\n",

    "class Key\n"
    "class Boxed\n"
    "class GenFoo[X]\n"
    "  new ref create() => None\n"
    "type CompactedGen[X: Key #read] is GenFoo[X->Key ref] val\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)]():\n"
    "    (CompactedGen[U] | GenFoo[Key val] iso^)\n"
    "  =>\n"
    "    GenFoo[Key val]\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Bang[X] is X!\n"
    "type Id[X] is X\n"
    "type AliasVal[X: Key #read] is X->Foo val\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)](): Bang[AliasVal[U]] => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Bang[X] is X!\n"
    "type Id[X] is X\n"
    "type AliasVal[X: Key #read] is X->Foo val\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)](): Bang[Id[AliasVal[U]]] => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Bang[X] is X!\n"
    "type AliasVal[X: Key #read] is X->Foo val\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    Bang[(AliasVal[U] | Foo val)]\n"
    "  =>\n"
    "    Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)](): (U->Foo ref | Foo val) => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)](): ((U->Foo ref, U8) | Any val) =>\n"
    "    Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    ((AliasView[U], U8) | Any val)\n"
    "  =>\n"
    "    Foo\n",

    "trait SuperI\n"
    "trait SubI is SuperI\n"
    "class Key\n"
    "class Boxed\n"
    "class Foo is SubI\n"
    "  new ref create() => None\n"
    "type ViewSubI[X: Key #read] is X->SubI ref\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](): (ViewSubI[U] & SuperI val) =>\n"
    "    Foo\n",

    "trait GenSuperI[X]\n"
    "trait GenSubI[X] is GenSuperI[X]\n"
    "class Key\n"
    "class Boxed\n"
    "class GenSubFoo[X] is GenSubI[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[A: (Key #any & Boxed #any), U: (A & (Key trn | Key ref))]():\n"
    "    (U->GenSubI[U] iso^ & U->GenSuperI[U] iso^)\n"
    "  =>\n"
    "    GenSubFoo[U]\n",

    "class Key\n"
    "class Boxed\n"
    "class RecBox[X]\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type RecView[X: Key #read] is (X->Foo ref | RecBox[RecView[X]] val)\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)](): (RecView[U] | Any val) => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class GenPair[X, Y]\n"
    "  new ref create() => None\n"
    "type MixedCompact[X: Key #read, Y: Key #read] is\n"
    "  GenPair[X->Key ref, Y->Key ref] val\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val), V: (Key #read & Boxed #read)]():\n"
    "    (MixedCompact[U, V] | GenPair[Key val, V->Key ref] iso^)\n"
    "  =>\n"
    "    GenPair[Key val, V->Key ref]\n",

    "class Key\n"
    "class Boxed\n"
    "class GenPair[X, Y]\n"
    "  new ref create() => None\n"
    "type Sneaky[X: Key #read, Y: Key #read] is\n"
    "  (GenPair[X->Key ref, Y->Key ref] val |\n"
    "    GenPair[Key val, Y->Key ref] iso^)\n"
    "primitive P\n"
    "  fun f[U1: (Key val & Boxed val), U2: (Key #read & Boxed #read)]():\n"
    "    Sneaky[U1, U2]\n"
    "  =>\n"
    "    GenPair[Key val, U2->Key ref]\n",

    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "class Evil[X] is Base[Key val]\n"
    "class BaseImpl[X] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Evil[U->Key ref] iso^ | Base[Key val] val)\n"
    "  =>\n"
    "    BaseImpl[Key val]\n",

    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "class Sub[X] is Base[X]\n"
    "class BaseImpl[X] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] iso^ | Base[U->Boxed ref] val)\n"
    "  =>\n"
    "    BaseImpl[U->Boxed ref]\n",

    "class Key\n"
    "class Boxed\n"
    "class Sub[X]\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] iso^ | Any val)\n"
    "  =>\n"
    "    Foo\n",

    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "class Sub2[X, Y] is Base[X]\n"
    "class BaseImpl[X] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read), V: (Key #read & Boxed #read)]():\n"
    "    (Sub2[U->Key ref, V->Key ref] iso^ | Base[U->Key ref] val)\n"
    "  =>\n"
    "    BaseImpl[U->Key ref]\n",

    "class Key\n"
    "class Boxed\n"
    "interface Empty1[X]\n"
    "interface Empty2[X]\n"
    "class Good\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Empty2[U->Key ref] val | Empty1[U->Key ref] val)\n"
    "  =>\n"
    "    Good\n",

    "class Key\n"
    "class Boxed\n"
    "interface Empty[X]\n"
    "class Good\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Empty[U->Key ref] val | Any val)\n"
    "  =>\n"
    "    Good\n",

    "class Key\n"
    "class Boxed\n"
    "interface Empty[X]\n"
    "class Good\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Empty[U->Key ref] val & Any val)\n"
    "  =>\n"
    "    Good\n",

    "class Key\n"
    "class Boxed\n"
    "interface Empty[X]\n"
    "class Good\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Empty[U->Key ref] val | Empty[Key val] val)\n"
    "  =>\n"
    "    Good\n",

    "class Key\n"
    "class Boxed\n"
    "interface Empty[X]\n"
    "class Good\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Empty[U->Key ref] val & Empty[Key val] val)\n"
    "  =>\n"
    "    Good\n",

    "class Key\n"
    "class Boxed\n"
    "interface I1[X]\n"
    "  fun f(x: Key val)\n"
    "interface I2[X]\n"
    "  fun f(x: X)\n"
    "class I2Impl[X] is I2[X]\n"
    "  new ref create() => None\n"
    "  fun f(x: X) => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (I2[U->Key ref] val | I1[U->Key ref] iso^)\n"
    "  =>\n"
    "    I2Impl[U->Key ref]\n",

    "class Key\n"
    "class Boxed\n"
    "interface I1[X]\n"
    "  fun f(x: X)\n"
    "interface I2[X] is I1[X]\n"
    "  fun g()\n"
    "class I2Impl[X] is I2[X]\n"
    "  new ref create() => None\n"
    "  fun f(x: X) => None\n"
    "  fun g() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (I2[U->Key ref] val | I1[U->Key ref] iso^)\n"
    "  =>\n"
    "    I2Impl[U->Key ref]\n",

    "class Key\n"
    "class Boxed\n"
    "trait BaseT[X]\n"
    "interface MidI[X] is BaseT[X]\n"
    "class SubC[X] is MidI[X]\n"
    "class Good[X] is BaseT[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (SubC[U->Key ref] iso^ | BaseT[U->Key ref] val)\n"
    "  =>\n"
    "    Good[U->Key ref]\n",

    "class Key\n"
    "class Boxed\n"
    "trait Base[X, Y]\n"
    "class Sub[A, B] is Base[A val, B]\n"
    "class BaseImpl[X, Y] is Base[X, Y]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref, U->Key ref] iso^ | Base[Key val, U->Key ref] val)\n"
    "  =>\n"
    "    BaseImpl[Key val, U->Key ref]\n",

    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "class Sub[A] is Base[A val]\n"
    "class BaseImpl[X] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] iso^ | Base[U->Key ref] val)\n"
    "  =>\n"
    "    BaseImpl[U->Key ref]\n",

    "class Key\n"
    "class Boxed\n"
    "trait Base[X: Any #any*]\n"
    "class Sub[A: Any #any] is Base[A^]\n"
    "class BaseImpl[X: Any #any*] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key iso] iso^ | Base[U->Key iso] val)\n"
    "  =>\n"
    "    BaseImpl[U->Key iso]\n",

    "class Key\n"
    "class Boxed\n"
    "type Ign[Z] is Key val\n"
    "trait Base[X, Y]\n"
    "class Sub[A, B] is Base[Ign[A], B]\n"
    "class BaseImpl[X, Y] is Base[X, Y]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref, U->Key ref] iso^ |\n"
    "      Base[Ign[None val], U->Key ref] val)\n"
    "  =>\n"
    "    BaseImpl[Ign[None val], U->Key ref]\n",

    "class Key\n"
    "class Boxed\n"
    "trait Base[X, Y]\n"
    "class Sub[X: Key #read, Y] is Base[X->Key ref, Y]\n"
    "class BaseImpl[X, Y] is Base[X, Y]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val), V: (Key #read & Boxed #read)]():\n"
    "    (Sub[U, V->Key ref] iso^ | Base[Key val, V->Key ref] val)\n"
    "  =>\n"
    "    BaseImpl[Key val, V->Key ref]\n",

    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Key\n"
    "class Boxed\n"
    "trait Base[X, Y]\n"
    "class SubImpl[X: Impl #read, Y] is Base[X->Impl ref, Y]\n"
    "class BaseImpl[X, Y] is Base[X, Y]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[A: (Impl val & GrowTwo[U8] val), B: (A & Impl val),\n"
    "    V: (Key #read & Boxed #read)]():\n"
    "    (SubImpl[B, V->Key ref] iso^ | Base[Impl val, V->Key ref] val)\n"
    "  =>\n"
    "    BaseImpl[Impl val, V->Key ref]\n",

    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "class Sub[X] is Base[X]\n"
    "class BaseImpl[X] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key ref] ref | Sub[U->Key ref] iso^ | Base[U->Key ref] val)\n"
    "  =>\n"
    "    BaseImpl[U->Key ref]\n",

    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "class Sub[X] is Base[X]\n"
    "class BaseImpl[X] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[TRead: Key #read, U: (Key #read & Boxed #read)]():\n"
    "    (TRead->Sub[U->Key ref] ref | Base[U->Key ref] val)\n"
    "  =>\n"
    "    BaseImpl[U->Key ref]\n",

    "class Key\n"
    "class Boxed\n"
    "trait SubI[X]\n"
    "interface Empty[X]\n"
    "class SubIImpl[X] is SubI[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (SubI[Key val] val & Empty[U->Key ref] val)\n"
    "  =>\n"
    "    SubIImpl[Key val]\n",

    "class Key\n"
    "class Boxed\n"
    "trait Base[X]\n"
    "trait TraitA[X] is Base[X]\n"
    "trait TraitB[X] is Base[X]\n"
    "class Foo[X] is (TraitA[X] & TraitB[X])\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    ((TraitA[U->Key ref] iso^ & TraitB[U->Key ref] iso^) |\n"
    "      Base[U->Key ref] val)\n"
    "  =>\n"
    "    Foo[U->Key ref]\n",

    "class Key\n"
    "class Boxed\n"
    "trait Base[X: Any #any*]\n"
    "class Sub[X: Any #any*] is Base[X]\n"
    "class BaseImpl[X: Any #any*] is Base[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (Sub[U->Key iso^] iso^ | Base[U->Key iso] val)\n"
    "  =>\n"
    "    BaseImpl[U->Key iso]\n",

    "class Arg\n"
    "  new ref create() => None\n"
    "interface MakeArg\n"
    "  new ref create(x: Arg ref)\n"
    "primitive P\n"
    "  fun f[T: MakeArg val](x: Arg ref, fb: T): T =>\n"
    "    iftype T <: MakeArg ref then T.create(x) else fb end\n",

    "interface Make\n"
    "  new ref create()\n"
    "primitive P\n"
    "  fun f[T: Make #read](fb: T): T =>\n"
    "    iftype T <: Make val then\n"
    "      iftype T <: Make ref then T.create() else fb end\n"
    "    else\n"
    "      fb\n"
    "    end\n",

    "class Other\n"
    "  new create(x: U8) => None\n"
    "interface Make\n"
    "  new ref create()\n"
    "primitive P\n"
    "  fun f[T: (Make val & Other val)](): T => T.create()\n",

    "class Other\n"
    "  new create(x: U8) => None\n"
    "interface Make\n"
    "  new ref create()\n"
    "primitive P\n"
    "  fun f[A: Make #read, B: (A & Other ref)](fb: A): A =>\n"
    "    iftype A <: Make val then A.create() else fb end\n",

    "class Cell\n"
    "trait BoxCell[X]\n"
    "  new ref create()\n"
    "trait Link[T]\n"
    "class CVal is BoxCell[Cell val]\n"
    "  new ref create() => None\n"
    "class CRef[T] is (BoxCell[Cell ref] & Link[T])\n"
    "  new ref create() => None\n"
    "class C\n"
    "  fun box f[A: BoxCell[this->Cell ref] #read,\n"
    "    B: (BoxCell[this->Cell ref] #read & Link[A])](\n"
    "    fb: A): A\n"
    "  =>\n"
    "    iftype A <: CVal val then\n"
    "      iftype B <: CRef[A] box then A.create() else fb end\n"
    "    else\n"
    "      fb\n"
    "    end\n",

    "class Other\n"
    "  new create(x: U8) => None\n"
    "interface Make\n"
    "  new ref create()\n"
    "primitive P\n"
    "  fun f[A: Make #read, B: A](fb: A): A =>\n"
    "    iftype B <: Other val then\n"
    "      iftype A <: Make val then A.create() else fb end\n"
    "    else\n"
    "      fb\n"
    "    end\n",

    "interface Make\n"
    "  new ref create()\n"
    "primitive P\n"
    "  fun f[A: Make #read, B: A](fb: A): A =>\n"
    "    iftype B <: Make ref then\n"
    "      iftype A <: Make val then A.create() else fb end\n"
    "    else\n"
    "      fb\n"
    "    end\n",

    "class Key\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "class G[A: Key #any, B: (A & Key #read)]\n"
    "  fun make(y: (B->Foo iso | Foo val)): (B->Foo iso^ | Foo val) =>\n"
    "    iftype B <: Key ref then\n"
    "      iftype A <: Key iso then Foo else consume y end\n"
    "    else\n"
    "      consume y\n"
    "    end\n",

    "trait SuperI\n"
    "trait SubI is SuperI\n"
    "class Key\n"
    "class Foo is SubI\n"
    "  new ref create() => None\n"
    "class G[A: Key #any, B: (A & Key #read)]\n"
    "  fun make(y: (B->SubI ref & B->SuperI ref)):\n"
    "    (B->SubI ref & B->SuperI ref)\n"
    "  =>\n"
    "    iftype B <: Key val then\n"
    "      iftype A <: Key iso then Foo else y end\n"
    "    else\n"
    "      y\n"
    "    end\n",

    "class Key\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "class G[A: Key #read, B: (A & Key val)]\n"
    "  fun make(y: A->Foo ref): A->Foo ref =>\n"
    "    iftype A <: Key val then\n"
    "      iftype B <: Key ref then Foo else y end\n"
    "    else\n"
    "      y\n"
    "    end\n",

    "class Key\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "class G[A: Key #read, B: (A & Key val)]\n"
    "  fun make(y: AliasView[A]): AliasView[A] =>\n"
    "    iftype A <: Key val then\n"
    "      iftype B <: Key ref then Foo else y end\n"
    "    else\n"
    "      y\n"
    "    end\n",

    "class Key\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "class GObjReverse[A: Key #read, B: (A & Key val)]\n"
    "  fun make() => None\n"
    "  fun make() iftype A <: Key val and B <: Key ref =>\n"
    "    object\n"
    "      fun f(y: AliasView[A], z: (B | None)): AliasView[A] => Foo\n"
    "    end\n",

    "class Key\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "class GObjRev[A: B, B: Key #read]\n"
    "  fun make() => None\n"
    "  fun make() iftype B <: Key val and A <: Key ref =>\n"
    "    object\n"
    "      fun f(y: AliasView[B], z: (A | None)): AliasView[B] => Foo\n"
    "    end\n",

    "class Key\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Id[X] is X\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "class GObjAliasSib[A: Key #read, B: (Id[A] & Key val)]\n"
    "  fun make() => None\n"
    "  fun make() iftype A <: Key val and B <: Key ref =>\n"
    "    object\n"
    "      fun f(y: AliasView[A], z: (B | None)): AliasView[A] => Foo\n"
    "    end\n",

    "class Key\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "class GObjChain[A: Key #read, B: A, C: (B & Key val)]\n"
    "  fun make() => None\n"
    "  fun make() iftype A <: Key val and C <: Key ref =>\n"
    "    object\n"
    "      fun f(y: AliasView[A], z1: (B | None), z2: (C | None)):\n"
    "        AliasView[A]\n"
    "      =>\n"
    "        Foo\n"
    "    end\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "class GChain[A: Key #read, B: A, C: (B & Boxed val)]\n"
    "  fun make(y: AliasView[A]): AliasView[A] =>\n"
    "    iftype A <: Key val then Foo else y end\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "class GMethodTp[A: Key #read]\n"
    "  fun f[M: (A & Boxed val)](y: AliasView[A]): AliasView[A] =>\n"
    "    iftype A <: Key val then Foo else y end\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "class GObjMethodTp[A: Key #read]\n"
    "  fun make() => None\n"
    "  fun make() iftype A <: Key val =>\n"
    "    object\n"
    "      fun f[M: (A & Boxed val)](y: AliasView[A]): AliasView[A] => Foo\n"
    "    end\n",

    "class Key\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "class GObjMethodFromSib[A: Key #read, B: (A & Key val)]\n"
    "  fun make() => None\n"
    "  fun make() iftype A <: Key val and B <: Key ref =>\n"
    "    object\n"
    "      fun f[M: A](y: AliasView[M], z: (B | None)): AliasView[M] => Foo\n"
    "    end\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "class G17[A: Key #read, B: (A & Boxed val),\n"
    "  T1: Key val, T2: Key val, T3: Key val, T4: Key val, T5: Key val,\n"
    "  T6: Key val, T7: Key val, T8: Key val, T9: Key val, T10: Key val,\n"
    "  T11: Key val, T12: Key val, T13: Key val, T14: Key val, T15: Key val]\n"
    "  fun make(y: AliasView[A]): AliasView[A] =>\n"
    "    iftype A <: Key val then Foo else y end\n",

    "class Key\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Id[X: Any #any*] is X\n"
    "class G[A: Key #any, B: (A & Key #read)]\n"
    "  fun make(y: Id[(B->Foo iso | Foo val)]):\n"
    "    Id[(B->Foo iso^ | Foo val)]\n"
    "  =>\n"
    "    iftype B <: Key ref then\n"
    "      iftype A <: Key iso then Foo else consume y end\n"
    "    else\n"
    "      consume y\n"
    "    end\n",

    "trait SuperI\n"
    "trait SubI is SuperI\n"
    "class Key\n"
    "class Foo is SubI\n"
    "  new ref create() => None\n"
    "type Id[X] is X\n"
    "class G[A: Key #any, B: (A & Key #read)]\n"
    "  fun make(y: Id[(B->SubI ref & B->SuperI ref)]):\n"
    "    Id[(B->SubI ref & B->SuperI ref)]\n"
    "  =>\n"
    "    iftype B <: Key val then\n"
    "      iftype A <: Key iso then Foo else y end\n"
    "    else\n"
    "      y\n"
    "    end\n",

    "class Key\n"
    "interface I1\n"
    "  fun tag take(x: Key val)\n"
    "interface I2[X]\n"
    "  fun tag take(x: X)\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "  fun tag take(x: Key val) => None\n"
    "class G[A: Key #any, B: (A & Key #read)]\n"
    "  fun make(y: (I1 val & I2[B] val)): (I1 val & I2[B] val) =>\n"
    "    iftype B <: Key val then\n"
    "      iftype A <: Key iso then Foo else y end\n"
    "    else\n"
    "      y\n"
    "    end\n",

    "class Key\n"
    "interface I1\n"
    "  fun tag take(x: Key val)\n"
    "interface I2[X]\n"
    "  fun tag take(x: X)\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "  fun tag take(x: Key val) => None\n"
    "class G[A: Key #any, B: (A & Key #read)]\n"
    "  fun make(y: (I1 val & I2[B->Key ref] val)):\n"
    "    (I1 val & I2[B->Key ref] val)\n"
    "  =>\n"
    "    iftype B <: Key val then\n"
    "      iftype A <: Key iso then Foo else y end\n"
    "    else\n"
    "      y\n"
    "    end\n",

    "class Key\n"
    "interface I1\n"
    "  fun tag give(): Key val\n"
    "interface I2[X]\n"
    "  fun tag give(): X\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "  fun tag give(): Key val => Key\n"
    "class G[A: Key #any, B: (A & Key #read)]\n"
    "  fun make(y: (I2[B] val | I1 val)): (I2[B] val | I1 val) =>\n"
    "    iftype B <: Key val then\n"
    "      iftype A <: Key iso then Foo else y end\n"
    "    else\n"
    "      y\n"
    "    end\n",

    "class Key\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "class G[A: Key #any, B: (A & Key #read)]\n"
    "  fun make(y: ((B->Foo ref, U8) | Any val)):\n"
    "    ((B->Foo ref, U8) | Any val)\n"
    "  =>\n"
    "    iftype B <: Key val then\n"
    "      iftype A <: Key iso then Foo else y end\n"
    "    else\n"
    "      y\n"
    "    end\n",

    "class Key\n"
    "trait SuperI[X]\n"
    "trait SubI is SuperI[Key val]\n"
    "class Foo is SubI\n"
    "  new ref create() => None\n"
    "type AliasIsect[X: Key #read] is (SubI val & SuperI[X->Key ref] val)\n"
    "class G[A: Key #any, B: (A & Key #read)]\n"
    "  fun make(y: AliasIsect[B]): AliasIsect[B] =>\n"
    "    iftype B <: Key val then\n"
    "      iftype A <: Key iso then Foo else y end\n"
    "    else\n"
    "      y\n"
    "    end\n",

    "class Key\n"
    "class GenFoo[X]\n"
    "  new ref create() => None\n"
    "type AliasUnion[X: Key #read] is\n"
    "  (GenFoo[X->Key ref] val | GenFoo[Key val] val)\n"
    "class G[A: Key #any, B: (A & Key #read)]\n"
    "  fun make(y: AliasUnion[B]): AliasUnion[B] =>\n"
    "    iftype B <: Key val then\n"
    "      iftype A <: Key iso then GenFoo[Key val] else y end\n"
    "    else\n"
    "      y\n"
    "    end\n",

    "class Key\n"
    "trait SuperI[X]\n"
    "trait SubI is SuperI[Key val]\n"
    "class Foo is SubI\n"
    "  new ref create() => None\n"
    "type WrapIsect[X] is (SubI val & SuperI[X] val)\n"
    "class G[A: Key #any, B: (A & Key #read)]\n"
    "  fun make(y: WrapIsect[B->Key ref]): WrapIsect[B->Key ref] =>\n"
    "    iftype B <: Key val then\n"
    "      iftype A <: Key iso then Foo else y end\n"
    "    else\n"
    "      y\n"
    "    end\n",

    "class Key\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "class GObjTrans[A: Key #read, B: A]\n"
    "  fun make() => None\n"
    "  fun make() iftype A <: Key val =>\n"
    "    object\n"
    "      fun f(y: AliasView[B]): AliasView[B] =>\n"
    "        iftype B <: Key ref then Foo else y end\n"
    "    end\n",

    "class Key\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Id[X] is X\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "class GObjTransAlias[A: Key #read, B: Id[A]]\n"
    "  fun make() => None\n"
    "  fun make() iftype A <: Key val =>\n"
    "    object\n"
    "      fun f(y: AliasView[B]): AliasView[B] =>\n"
    "        iftype B <: Key ref then Foo else y end\n"
    "    end\n",

    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "class G3[T: Boxed #read]\n"
    "  fun make(y: T->Foo ref): T->Foo ref =>\n"
    "    iftype T <: Boxed val then\n"
    "      iftype T <: Boxed ref then Foo else y end\n"
    "    else\n"
    "      y\n"
    "    end\n",

    "class A\n"
    "class B\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun box g[X: (A ref & B ref)](): X->Foo iso^ => Foo\n",

    "trait TB\n"
    "class A\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun box g[X: (A ref & TB ref)](): X->Foo iso^ => Foo\n",

    "class A\n"
    "class B\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun box g[X: (A #read & B #read)](): X ref->Foo iso^ => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Through[L: Any #read] is L->Foo iso^\n"
    "primitive P\n"
    "  fun box g[U: (Key ref & Boxed ref)]():\n"
    "    Through[U->Boxed ref] => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f1[U: (Key val & Boxed val)](): U->Foo ref => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f2[U: (Key #read & Boxed #read)](): U->Foo val => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "primitive P\n"
    "  fun f3[U: (Key val & Boxed val)]():\n"
    "    ((AliasView[U], U8) | Any val) => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](): (U->Foo ref | Any val) => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](): (U->Foo ref | Foo val) => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    (U->Foo val | Any val) => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)]() =>\n"
    "    let x: ((AliasView[U], U8) | Any val) = Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Bar\n"
    "trait Box[X]\n"
    "class Foo[X: Key #read] is Box[X->Bar ref]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)]():\n"
    "    (U->Foo[U] ref | Box[U->Bar ref] val) => Foo[U]\n",

    "class Key\n"
    "class Boxed\n"
    "class Bar\n"
    "trait Box[X]\n"
    "class Foo[X: Key #read] is Box[X->Bar ref]\n"
    "  new ref create() => None\n"
    "type BoxView[X: Key #read] is Box[X->Bar ref] val\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)]():\n"
    "    (U->Foo[U] ref | BoxView[U]) => Foo[U]\n",

    "class Key\n"
    "class Boxed\n"
    "class Bar\n"
    "trait Box[X]\n"
    "class Foo[X: Key #read] is Box[X->Bar ref]\n"
    "  new ref create() => None\n"
    "type BoxOnly[X] is Box[X]\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)]():\n"
    "    (U->Foo[U] ref | BoxOnly[U->Bar ref] val) => Foo[U]\n",

    "class Key\n"
    "class Boxed\n"
    "class Bar\n"
    "trait val BoxVal[X]\n"
    "class Foo[X: Key #read] is BoxVal[X->Bar ref]\n"
    "  new ref create() => None\n"
    "type BoxOnly[X] is BoxVal[X]\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)]():\n"
    "    (U->Foo[U] ref | BoxOnly[U->Bar ref]) => Foo[U]\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type WrapTop[X] is (X | None)\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)]():\n"
    "    (WrapTop[U->Foo ref] | Any val) => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)]():\n"
    "    ({(): U->Foo ref} val | Any val) => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type WrapLam[X: Key #read] is {(): X->Foo ref} val\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)]():\n"
    "    (WrapLam[U] | Any val) => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)]():\n"
    "    ({(U->Foo ref)} val | Any val) => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Box[X]\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)]():\n"
    "    ({[Y: Box[U->Foo ref] val]()} val | Any val) => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Box[X]\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Rec[X] is (X | Box[Rec[X]])\n"
    "primitive P\n"
    "  fun f[T: Key #read, U: (Key val & Boxed val)]():\n"
    "    (Box[T->Rec[U]] val | Any val) => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Id[X] is X\n"
    "type Outer[T: Key #read] is (Id[T]->Foo ref | Any val)\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](): Outer[U] => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Box[X]\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Mix[X: Key #read] is (X | Box[X->Foo ref] val)\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)]():\n"
    "    (Mix[U] | Any val) => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type ValView[X: Key #read] is (X->Foo val | Any val)\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)](): ValView[U] => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type ValView2[X: Key val] is (X->Foo ref | Any val)\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](): ValView2[U] => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class GenFoo[X]\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)]():\n"
    "    U->GenFoo[U] val => GenFoo[U]\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](): box->(U->Foo ref) => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key iso & Boxed iso)](p: U->(Foo ref, Foo ref)) =>\n"
    "    var x = p._1\n"
    "    x = Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](\n"
    "    cond: Bool, u_foo: U->Foo ref, any_v: Any val)\n"
    "  =>\n"
    "    var x = if cond then u_foo else any_v end\n"
    "    x = Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read), B: U]() =>\n"
    "    iftype U <: Key val then\n"
    "      let x: B->Foo ref = Foo\n"
    "    end\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read), B: U]() =>\n"
    "    iftype U <: Key val then\n"
    "      object\n"
    "        fun g(): B->Foo ref => Foo\n"
    "      end\n"
    "    end\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read), B: U](): (B->Foo ref | None) =>\n"
    "    None\n"
    "  fun f[U: (Key #read & Boxed #read), B: U](): (B->Foo ref | None)\n"
    "    iftype U <: Key val\n"
    "  =>\n"
    "    Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)](\n"
    "    cond: Bool, u_foo: U->Foo ref, any_v: Any val)\n"
    "  =>\n"
    "    iftype U <: Key val then\n"
    "      var x = if cond then u_foo else any_v end\n"
    "      x = Foo\n"
    "    end\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key #read & Boxed #read)](\n"
    "    cond: Bool, u_foo: U->Foo ref)\n"
    "  =>\n"
    "    iftype U <: Key val then\n"
    "      var x = if cond then u_foo else (let y: U->Foo ref = u_foo; y)\n"
    "        end\n"
    "      x = Foo\n"
    "    end\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Through[L: Any #read] is L->Foo iso^\n"
    "primitive P\n"
    "  fun f[U: (Key ref & Boxed ref), V: Boxed ref]():\n"
    "    Through[U->V] => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type ThroughRef[L: Any #read] is L->Foo ref\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)]():\n"
    "    ThroughRef[U->Boxed val] => Foo\n",

    "trait TB\n"
    "class A is TB\n"
    "  let f: Foo ref = Foo\n"
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type ThroughRef[L: Any #read] is L->Foo ref\n"
    "primitive P\n"
    "  fun f[T: (A val & TB val), U: (Key val & Boxed val)]():\n"
    "    ThroughRef[T->U] => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "class A2[U: (Key val & Boxed val)]\n"
    "  fun take(x: U->Foo ref) => None\n"
    "class B2\n"
    "  fun take(x: Foo val) => None\n"
    "primitive P\n"
    "  fun bad[U: (Key val & Boxed val)](r: (A2[U] | B2)) => r.take(Foo)\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "trait I1[U: (Key val & Boxed val)]\n"
    "  fun take(x: U->Foo ref)\n"
    "trait I2\n"
    "  fun take(x: Foo val)\n"
    "primitive P\n"
    "  fun bad[U: (Key val & Boxed val)](r: (I1[U] & I2)) => r.take(Foo)\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "class A1[U: (Key val & Boxed val)]\n"
    "  fun get(): U->Foo ref => get()\n"
    "class B1\n"
    "  fun get(): Foo val => Foo\n"
    "primitive P\n"
    "  fun bad[U: (Key val & Boxed val)](r: (A1[U] | B1)) =>\n"
    "    var x = r.get()\n"
    "    x = Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "trait I1[U: (Key val & Boxed val)]\n"
    "  fun get(): U->Foo ref\n"
    "trait I2\n"
    "  fun get(): Foo val\n"
    "primitive P\n"
    "  fun bad[U: (Key val & Boxed val)](r: (I1[U] & I2)) =>\n"
    "    var x = r.get()\n"
    "    x = Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "trait I1[U: (Key val & Boxed val)]\n"
    "  fun get(): U->Any ref\n"
    "trait I2[U: (Key val & Boxed val)]\n"
    "  fun get(): U->Foo ref\n"
    "primitive P\n"
    "  fun bad[U: (Key val & Boxed val)](r: (I1[U] & I2[U])) =>\n"
    "    var x = r.get()\n"
    "    x = Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "trait I1[U: (Key val & Boxed val)]\n"
    "  fun take(x: U->Foo ref)\n"
    "trait I2\n"
    "  fun take(x: Foo val)\n"
    "trait I3\n"
    "  fun take(x: Any val)\n"
    "primitive P\n"
    "  fun bad[U: (Key val & Boxed val)](r: ((I1[U] & I2) | I3)) =>\n"
    "    r.take(Foo)\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "class C\n"
    "  fun box f[U: (Key val & Boxed val)](): this->(U->Foo ref) => Foo\n",

    "trait TB\n"
    "class Key is TB\n"
    "class Boxed is TB\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Inner[X: TB #read] is X->Foo val\n"
    "type Outer[Y: TB #read] is (Inner[Y] | Any val)\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](): Outer[U] => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type GenericLam[X: Key #read] is {[U: X](): U->Foo ref} val\n"
    "primitive P\n"
    "  fun f[X: (Key val & Boxed val)](): (GenericLam[X] | Any val) => Foo\n",

    "trait TB\n"
    "  new create()\n"
    "class A is TB\n"
    "  let f: Foo ref = Foo\n"
    "  new create() => None\n"
    "class Key is TB\n"
    "  new create() => None\n"
    "class Boxed is TB\n"
    "  new create() => None\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type GenericLam[X: TB #read] is {[U: X](): U->Foo ref} val\n"
    "primitive P\n"
    "  fun f[T: (A val & TB val), X: (Key val & Boxed val)]():\n"
    "    (GenericLam[T] | GenericLam[X] | Any val)\n"
    "  =>\n"
    "    Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)]():\n"
    "    ({[Y: Any #any = U->Foo ref]()} val | Any val) => Foo\n",

    "trait TB\n"
    "class A is TB\n"
    "  let f: Foo ref = Foo\n"
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type Through[L: Any #read] is L->Foo iso^\n"
    "primitive P\n"
    "  fun f[T: (A ref & TB ref), U: (Key ref & Boxed ref)]():\n"
    "    Through[T->U] => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key iso & Boxed iso), A: Any #any](\n"
    "    p: U->(Foo ref, A), any_v: Any val)\n"
    "  =>\n"
    "    var x =\n"
    "      iftype A <: (Foo ref | Foo val) then\n"
    "        p._1\n"
    "      else\n"
    "        any_v\n"
    "      end\n"
    "    x = Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key iso & Boxed iso), A: Any #any](\n"
    "    p: U->(Foo ref, A), any_v: Any val)\n"
    "  =>\n"
    "    var x =\n"
    "      iftype A <: Foo ref then\n"
    "        p._1\n"
    "      else\n"
    "        any_v\n"
    "      end\n"
    "    x = Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[U: (Key iso & Boxed iso), A: Any #any](\n"
    "    p: U->(A, Foo ref), any_v: Any val)\n"
    "  =>\n"
    "    var x =\n"
    "      iftype A <: Foo ref then\n"
    "        p._1\n"
    "      else\n"
    "        any_v\n"
    "      end\n"
    "    x = Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasLam[X: Key val] is {[V: X](): V->Foo ref} val\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](): (AliasLam[U] | Any val) => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type ViewLeft[L: Any #read] is L->Foo ref\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)]():\n"
    "    ViewLeft[(U->Key val | U->Key val)]\n"
    "  =>\n"
    "    Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type AliasLamU[X: Key val] is ({[V: X](): V->Foo ref} val | Any val)\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](): AliasLamU[U] => Foo\n",

    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "trait I1\n"
    "  fun box get(): this->Foo ref\n"
    "trait I2\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](x: (U->I1 ref & I2 val)) =>\n"
    "    var y = x.get()\n"
    "    y = Foo\n"
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src, "verify"));
  }

  const char* const forced[] = {
    "primitive P\n"
    "  fun f[D: (Impl #read | Other #read), A: (D & Impl #read),\n"
    "    B: (Box[D] & Box[Impl val]), C: (Box[D] &\n"
    "    Box[Other val])](): A =>\n"
    "    A.create()\n",

    "primitive P\n"
    "  fun f[A: Impl #read, K: Any #read, B: (Pair[A, K] &\n"
    "    (Pair[Impl val, Impl val] | Pair[Impl ref, Impl box])),\n"
    "    C: (Box[K] & Box[Impl val]), E: (Box[K] &\n"
    "    Box[Other val])](): A =>\n"
    "    A.create()\n",

    "primitive P\n"
    "  fun f[D: Impl val, K: Impl ref, A: Impl #read, B: (Box[D] &\n"
    "    Box[K]), C: (Box[A] & Box[D])](): A =>\n"
    "    A.create()\n",

    "primitive P\n"
    "  fun f[D: Impl ref, K: Impl val, A: Impl #read, B: (Box[D] &\n"
    "    Box[K]), C: (Box[A] & Box[K])](): A =>\n"
    "    A.create()\n",

    "primitive P\n"
    "  fun f[D: Impl #read, A: D, B: (Box[D] & Box[B])](): A =>\n"
    "    A.create()\n",

    "primitive P\n"
    "  fun f[D: Impl #read, A: D, C: (Box[D] & Box[Impl val]),\n"
    "    X: Any #any, B: (Pair[D, X] & Pair[D, Box[X]])](): A =>\n"
    "    A.create()\n",

    "primitive P\n"
    "  fun f[D: Impl #read, A: D, C: (Box[D] & Box[Impl val]),\n"
    "    X: Any #any, Y: Any #any, B: (Pair[D, X] & Pair[D, Box[Y]]),\n"
    "    E: (Pair[D, Y] & Pair[D, Box[X]])](): A =>\n"
    "    A.create()\n",

    "primitive P\n"
    "  fun f[D: Impl #read, A: D, C: (Box[D] & Box[Impl val]),\n"
    "    X: Any #any, B: (Pair[D, X] & Pair[D, (X, None)])](): A =>\n"
    "    A.create()\n",

    "primitive P\n"
    "  fun f[D: Impl #read, A: D, C: (Box[D] & Box[Impl val]),\n"
    "    X: Any #any, B: (Pair[D, (X, X)] & Pair[D, (Impl val,\n"
    "    Other val)])](): A =>\n"
    "    A.create()\n",

    "primitive P\n"
    "  fun f[D: Impl #read, A: D, C: (Box[D] & Box[Impl val]),\n"
    "    X: Any #any, B: (Pair[D, X] & Pair[D, Impl val]), E: (Box[X] &\n"
    "    Box[Other val])](): A =>\n"
    "    A.create()\n"
  };

  for(const char* body : forced)
  {
    SCOPED_TRACE(body);
    TearDown();
    SetUp();
    DO(test_compile((std::string(forced_typearg_preamble) + body).c_str(),
      "verify"));
  }

  const char* g2_targets[] = {
    "B->Foo ref",
    "B->(Foo ref | Foo val)",
    "B->AliasUnion",
    "B->(SubI ref & SuperI ref)",
    "B->AliasIsect",
    "AliasView[B]",
    "AliasView[B]!",
    "AliasBang[B]",
    "Id[AliasView[B]!]",
    "Bang[AliasView[B]]",
    "AliasView2[B->Boxed ref, Foo ref]",
    "Id[B]->Foo ref",
    "B->AliasView[B]",
  };

  for(const char* target : g2_targets)
  {
    std::string src =
      "trait SuperI\n"
      "trait SubI is SuperI\n"
      "class Key\n"
      "class Boxed\n"
      "class Foo is SubI\n"
      "  new ref create() => None\n"
      "type Id[X] is X\n"
      "type Bang[X] is X!\n"
      "type AliasUnion is (Foo ref | Foo val)\n"
      "type AliasIsect is (SubI ref & SuperI ref)\n"
      "type AliasView[X: Key #read] is X->Foo ref\n"
      "type AliasBang[X: Key #read] is AliasView[X]!\n"
      "type AliasView2[L: Boxed #read, R] is L->R\n"
      "class G2[A: Key #any, B: (A & Key #read)]\n"
      "  fun make(y: " + std::string(target) + "): " +
      std::string(target) + " =>\n"
      "    iftype B <: Key val then\n"
      "      iftype A <: Key iso then Foo else y end\n"
      "    else\n"
      "      y\n"
      "    end\n";

    SCOPED_TRACE(target);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }
}
