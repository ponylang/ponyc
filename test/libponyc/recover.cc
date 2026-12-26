#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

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
  // foo.x is Foo[A] box->A, which is A box when A is ref.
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

TEST_F(RecoverTest, CantAutoRecover_NonCtor_TryBothBranchesCtor)
{
  const char* src =
    "class Foo\n"
    "  new create() => None\n"
    "  new partial_create() ? => error\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let v: Foo val = try Foo.partial_create()? else Foo.create() end";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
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

TEST_F(RecoverTest, CantAutoRecover_NonCtor_SequenceEndingWithCtor)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = [1]\n"
    "    let v: Array[U8] val = (a; Array[U8].create())";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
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
