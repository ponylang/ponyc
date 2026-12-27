#include <gtest/gtest.h>
#include <platform.h>

#include <type/cap.h>
#include <ast/token.h>

#ifndef FOREACH_CAP
#define FOREACH_CAP(cap_param, constraint) \
token_id cap_param ## __array[6]; \
int cap_param ## __length = reify_cap_bounds(constraint, cap_param ## __array); \
int cap_param ## __i = 0; \
token_id cap_param; \
while(cap_param ## __i < cap_param ## __length) \
  if(1) {\
    cap_param = cap_param ## __array[cap_param ## __i]; \
    cap_param ## __i ++; \
    goto cap_param ## __label; \
  } else \
    cap_param ## __label :

#endif

class CapTest : public testing::Test
{
protected:
  static const token_id iso = TK_ISO;
  static const token_id trn = TK_TRN;
  static const token_id ref = TK_REF;
  static const token_id val = TK_VAL;
  static const token_id box = TK_BOX;
  static const token_id tag = TK_TAG;

  static const token_id read = TK_CAP_READ;
  static const token_id send = TK_CAP_SEND;
  static const token_id share = TK_CAP_SHARE;
  static const token_id alias = TK_CAP_ALIAS;
  static const token_id any = TK_CAP_ANY;

  static const token_id none = TK_NONE;
  static const token_id hat = TK_EPHEMERAL;

  int reify_cap_bounds(token_id cap, token_id dest_cap[6])
  {
    for (int i = 0; i < 6; i++) {
      dest_cap[i] = TK_NONE;
    }
    switch (cap) {
      case TK_ISO:
      case TK_TRN:
      case TK_REF:
      case TK_VAL:
      case TK_BOX:
      case TK_TAG:
        dest_cap[0] = cap;
        return 1;

      case TK_CAP_SEND:
        dest_cap[0] = TK_ISO;
        dest_cap[1] = TK_VAL;
        dest_cap[2] = TK_TAG;
        return 3;

      case TK_CAP_SHARE:
        dest_cap[0] = TK_VAL;
        dest_cap[1] = TK_TAG;
        return 2;

      case TK_CAP_READ:
        dest_cap[0] = TK_REF;
        dest_cap[1] = TK_VAL;
        dest_cap[2] = TK_BOX;
        return 3;

      case TK_CAP_ALIAS:
        dest_cap[0] = TK_REF;
        dest_cap[1] = TK_VAL;
        dest_cap[2] = TK_BOX;
        dest_cap[3] = TK_TAG;
        return 4;

      case TK_CAP_ANY:
        dest_cap[0] = TK_ISO;
        dest_cap[1] = TK_TRN;
        dest_cap[2] = TK_REF;
        dest_cap[3] = TK_VAL;
        dest_cap[4] = TK_BOX;
        dest_cap[5] = TK_TAG;
        return 6;

      default:
        return 0;
    }
  }

  bool is_sub(token_id sub, token_id sub_eph, token_id super, token_id sup_eph)
  {
    return is_cap_sub_cap(sub, sub_eph, super, sup_eph);
  }

  bool is_sub_constraint(token_id sub, token_id super)
  {
    return is_cap_sub_cap_constraint(sub, none, super, none);
  }

  bool is_sub_bound(token_id sub, token_id sub_eph, token_id super, token_id sup_eph)
  {
    return is_cap_sub_cap_bound(sub, sub_eph, super, sup_eph);
  }

  bool is_compat(token_id left, token_id right)
  {
    return is_cap_compat_cap(left, none, right, none, false);
  }

  token_id lower_viewpoint(token_id left, token_id right)
  {
    token_id eph = none;
    cap_view_lower(left, none, &right, &eph);
    return right;
  }

  token_id upper_viewpoint(token_id left, token_id right)
  {
    token_id eph = none;
    cap_view_upper(left, none, &right, &eph);
    return right;
  }

  struct viewpoint_result
  {
    token_id cap;
    token_id eph;
    bool defined;
  };

  viewpoint_result lower_viewpoint_full(token_id left_cap,
    token_id left_eph, token_id right_cap, token_id right_eph)
  {
    viewpoint_result r;
    r.cap = right_cap;
    r.eph = right_eph;
    r.defined = cap_view_lower(left_cap, left_eph, &r.cap, &r.eph);
    return r;
  }

  viewpoint_result upper_viewpoint_full(token_id left_cap,
    token_id left_eph, token_id right_cap, token_id right_eph)
  {
    viewpoint_result r;
    r.cap = right_cap;
    r.eph = right_eph;
    r.defined = cap_view_upper(left_cap, left_eph, &r.cap, &r.eph);
    return r;
  }
};

const token_id CapTest::iso;
const token_id CapTest::trn;
const token_id CapTest::ref;
const token_id CapTest::val;
const token_id CapTest::box;
const token_id CapTest::tag;

const token_id CapTest::read;
const token_id CapTest::send;
const token_id CapTest::share;
const token_id CapTest::alias;
const token_id CapTest::any;

const token_id CapTest::none;
const token_id CapTest::hat;

TEST_F(CapTest, SubChecksConstraints)
{
  // for capsets K1, K2
  // K1 <= K2 if every instantation of K1 <= every instantation of K2
  token_id caps[] = { iso, trn, ref, val, box, tag, read, send, share, alias, any};
  int num_caps = sizeof(caps) / sizeof(token_id);
  for (int i = 0; i < num_caps; i++) {
    for (int j = 0; j < num_caps; j++) {
      token_id subcap = caps[i];
      token_id supcap = caps[j];

      bool expected = true;
      FOREACH_CAP(inst_subcap, subcap)
      {
        FOREACH_CAP(inst_supcap, supcap)
        {
          expected &= is_sub(inst_subcap, none, inst_supcap, none);
        }
      }
      bool actual = is_sub(subcap, none, supcap, none);
      ASSERT_EQ(expected, actual) <<
        "is_cap_sub_cap(" <<
        token_id_desc(subcap) << ", " <<
        token_id_desc(supcap) << ") was " <<
        actual << " but expected " <<
        expected << " based on manual instantiation";
    }
  }
}
TEST_F(CapTest, SubConcrete)
{
  // Every possible instantiation of sub must be a subtype of every possible
  // instantiation of super.

  // iso
  EXPECT_TRUE(is_sub(iso, hat, iso, hat));
  EXPECT_TRUE(is_sub(iso, hat, iso, none));
  EXPECT_TRUE(is_sub(iso, hat, trn, hat));
  EXPECT_TRUE(is_sub(iso, hat, trn, none));
  EXPECT_TRUE(is_sub(iso, hat, ref, none));
  EXPECT_TRUE(is_sub(iso, hat, val, none));
  EXPECT_TRUE(is_sub(iso, hat, box, none));
  EXPECT_TRUE(is_sub(iso, hat, tag, none));

  // trn
  EXPECT_FALSE(is_sub(trn, hat, iso, hat));
  EXPECT_FALSE(is_sub(trn, hat, iso, none));
  EXPECT_TRUE(is_sub(trn, hat, trn, hat));
  EXPECT_TRUE(is_sub(trn, hat, trn, none));
  EXPECT_TRUE(is_sub(trn, hat, ref, none));
  EXPECT_TRUE(is_sub(trn, hat, val, none));
  EXPECT_TRUE(is_sub(trn, hat, box, none));
  EXPECT_TRUE(is_sub(trn, hat, tag, none));

  // ref
  EXPECT_FALSE(is_sub(ref, none, iso, hat));
  EXPECT_FALSE(is_sub(ref, none, iso, none));
  EXPECT_FALSE(is_sub(ref, none, trn, hat));
  EXPECT_FALSE(is_sub(ref, none, trn, none));
  EXPECT_TRUE(is_sub(ref, none, ref, none));
  EXPECT_FALSE(is_sub(ref, none, val, none));
  EXPECT_TRUE(is_sub(ref, none, box, none));
  EXPECT_TRUE(is_sub(ref, none, tag, none));

  // val
  EXPECT_FALSE(is_sub(val, none, iso, hat));
  EXPECT_FALSE(is_sub(val, none, iso, none));
  EXPECT_FALSE(is_sub(val, none, trn, hat));
  EXPECT_FALSE(is_sub(val, none, trn, none));
  EXPECT_FALSE(is_sub(val, none, ref, none));
  EXPECT_TRUE(is_sub(val, none, val, none));
  EXPECT_TRUE(is_sub(val, none, box, none));
  EXPECT_TRUE(is_sub(val, none, tag, none));

  // box
  EXPECT_FALSE(is_sub(box, none, iso, hat));
  EXPECT_FALSE(is_sub(box, none, iso, none));
  EXPECT_FALSE(is_sub(box, none, trn, hat));
  EXPECT_FALSE(is_sub(box, none, trn, none));
  EXPECT_FALSE(is_sub(box, none, ref, none));
  EXPECT_FALSE(is_sub(box, none, val, none));
  EXPECT_TRUE(is_sub(box, none, box, none));
  EXPECT_TRUE(is_sub(box, none, tag, none));

  // tag
  EXPECT_FALSE(is_sub(tag, none, iso, hat));
  EXPECT_FALSE(is_sub(tag, none, iso, none));
  EXPECT_FALSE(is_sub(tag, none, trn, hat));
  EXPECT_FALSE(is_sub(tag, none, trn, none));
  EXPECT_FALSE(is_sub(tag, none, ref, none));
  EXPECT_FALSE(is_sub(tag, none, val, none));
  EXPECT_FALSE(is_sub(tag, none, box, none));
  EXPECT_TRUE(is_sub(tag, none, tag, none));
}

TEST_F(CapTest, SubConstraint)
{
  // Every possible instantiation of sub must be a member of the set of every
  // possible instantiation of super.

  // iso
  EXPECT_TRUE(is_sub_constraint(iso, iso));
  EXPECT_FALSE(is_sub_constraint(iso, trn));
  EXPECT_FALSE(is_sub_constraint(iso, ref));
  EXPECT_FALSE(is_sub_constraint(iso, val));
  EXPECT_FALSE(is_sub_constraint(iso, box));
  EXPECT_FALSE(is_sub_constraint(iso, tag));
  EXPECT_FALSE(is_sub_constraint(iso, read));
  EXPECT_TRUE(is_sub_constraint(iso, send));
  EXPECT_FALSE(is_sub_constraint(iso, share));
  EXPECT_FALSE(is_sub_constraint(iso, alias));
  EXPECT_TRUE(is_sub_constraint(iso, any));

  // trn
  EXPECT_FALSE(is_sub_constraint(trn, iso));
  EXPECT_TRUE(is_sub_constraint(trn, trn));
  EXPECT_FALSE(is_sub_constraint(trn, ref));
  EXPECT_FALSE(is_sub_constraint(trn, val));
  EXPECT_FALSE(is_sub_constraint(trn, box));
  EXPECT_FALSE(is_sub_constraint(trn, tag));
  EXPECT_FALSE(is_sub_constraint(trn, read));
  EXPECT_FALSE(is_sub_constraint(trn, send));
  EXPECT_FALSE(is_sub_constraint(trn, share));
  EXPECT_FALSE(is_sub_constraint(trn, alias));
  EXPECT_TRUE(is_sub_constraint(trn, any));

  // ref
  EXPECT_FALSE(is_sub_constraint(ref, iso));
  EXPECT_FALSE(is_sub_constraint(ref, trn));
  EXPECT_TRUE(is_sub_constraint(ref, ref));
  EXPECT_FALSE(is_sub_constraint(ref, val));
  EXPECT_FALSE(is_sub_constraint(ref, box));
  EXPECT_FALSE(is_sub_constraint(ref, tag));
  EXPECT_TRUE(is_sub_constraint(ref, read));
  EXPECT_FALSE(is_sub_constraint(ref, send));
  EXPECT_FALSE(is_sub_constraint(ref, share));
  EXPECT_TRUE(is_sub_constraint(ref, alias));
  EXPECT_TRUE(is_sub_constraint(ref, any));

  // val
  EXPECT_FALSE(is_sub_constraint(val, iso));
  EXPECT_FALSE(is_sub_constraint(val, trn));
  EXPECT_FALSE(is_sub_constraint(val, ref));
  EXPECT_TRUE(is_sub_constraint(val, val));
  EXPECT_FALSE(is_sub_constraint(val, box));
  EXPECT_FALSE(is_sub_constraint(val, tag));
  EXPECT_TRUE(is_sub_constraint(val, read));
  EXPECT_TRUE(is_sub_constraint(val, send));
  EXPECT_TRUE(is_sub_constraint(val, share));
  EXPECT_TRUE(is_sub_constraint(val, alias));
  EXPECT_TRUE(is_sub_constraint(val, any));

  // box
  EXPECT_FALSE(is_sub_constraint(box, iso));
  EXPECT_FALSE(is_sub_constraint(box, trn));
  EXPECT_FALSE(is_sub_constraint(box, ref));
  EXPECT_FALSE(is_sub_constraint(box, val));
  EXPECT_TRUE(is_sub_constraint(box, box));
  EXPECT_FALSE(is_sub_constraint(box, tag));
  EXPECT_TRUE(is_sub_constraint(box, read));
  EXPECT_FALSE(is_sub_constraint(box, send));
  EXPECT_FALSE(is_sub_constraint(box, share));
  EXPECT_TRUE(is_sub_constraint(box, alias));
  EXPECT_TRUE(is_sub_constraint(box, any));

  // tag
  EXPECT_FALSE(is_sub_constraint(tag, iso));
  EXPECT_FALSE(is_sub_constraint(tag, trn));
  EXPECT_FALSE(is_sub_constraint(tag, ref));
  EXPECT_FALSE(is_sub_constraint(tag, val));
  EXPECT_FALSE(is_sub_constraint(tag, box));
  EXPECT_TRUE(is_sub_constraint(tag, tag));
  EXPECT_FALSE(is_sub_constraint(tag, read));
  EXPECT_TRUE(is_sub_constraint(tag, send));
  EXPECT_TRUE(is_sub_constraint(tag, share));
  EXPECT_TRUE(is_sub_constraint(tag, alias));
  EXPECT_TRUE(is_sub_constraint(tag, any));

  // #read {ref, val, box}
  EXPECT_FALSE(is_sub_constraint(read, iso));
  EXPECT_FALSE(is_sub_constraint(read, trn));
  EXPECT_FALSE(is_sub_constraint(read, ref));
  EXPECT_FALSE(is_sub_constraint(read, val));
  EXPECT_FALSE(is_sub_constraint(read, box));
  EXPECT_FALSE(is_sub_constraint(read, tag));
  EXPECT_TRUE(is_sub_constraint(read, read));
  EXPECT_FALSE(is_sub_constraint(read, send));
  EXPECT_FALSE(is_sub_constraint(read, share));
  EXPECT_TRUE(is_sub_constraint(read, alias));
  EXPECT_TRUE(is_sub_constraint(read, any));

  // #send {iso, val, tag}
  EXPECT_FALSE(is_sub_constraint(send, iso));
  EXPECT_FALSE(is_sub_constraint(send, trn));
  EXPECT_FALSE(is_sub_constraint(send, ref));
  EXPECT_FALSE(is_sub_constraint(send, val));
  EXPECT_FALSE(is_sub_constraint(send, box));
  EXPECT_FALSE(is_sub_constraint(send, tag));
  EXPECT_FALSE(is_sub_constraint(send, read));
  EXPECT_TRUE(is_sub_constraint(send, send));
  EXPECT_FALSE(is_sub_constraint(send, share));
  EXPECT_FALSE(is_sub_constraint(send, alias));
  EXPECT_TRUE(is_sub_constraint(send, any));

  // #share {val, tag}
  EXPECT_FALSE(is_sub_constraint(share, iso));
  EXPECT_FALSE(is_sub_constraint(share, trn));
  EXPECT_FALSE(is_sub_constraint(share, ref));
  EXPECT_FALSE(is_sub_constraint(share, val));
  EXPECT_FALSE(is_sub_constraint(share, box));
  EXPECT_FALSE(is_sub_constraint(share, tag));
  EXPECT_FALSE(is_sub_constraint(share, read));
  EXPECT_TRUE(is_sub_constraint(share, send));
  EXPECT_TRUE(is_sub_constraint(share, share));
  EXPECT_TRUE(is_sub_constraint(share, alias));
  EXPECT_TRUE(is_sub_constraint(share, any));

  // #alias {ref, val, box, tag}
  EXPECT_FALSE(is_sub_constraint(alias, iso));
  EXPECT_FALSE(is_sub_constraint(alias, trn));
  EXPECT_FALSE(is_sub_constraint(alias, ref));
  EXPECT_FALSE(is_sub_constraint(alias, val));
  EXPECT_FALSE(is_sub_constraint(alias, box));
  EXPECT_FALSE(is_sub_constraint(alias, tag));
  EXPECT_FALSE(is_sub_constraint(alias, read));
  EXPECT_FALSE(is_sub_constraint(alias, send));
  EXPECT_FALSE(is_sub_constraint(alias, share));
  EXPECT_TRUE(is_sub_constraint(alias, alias));
  EXPECT_TRUE(is_sub_constraint(alias, any));

  // #any {iso, trn, ref, val, box, tag}
  EXPECT_FALSE(is_sub_constraint(any, iso));
  EXPECT_FALSE(is_sub_constraint(any, trn));
  EXPECT_FALSE(is_sub_constraint(any, ref));
  EXPECT_FALSE(is_sub_constraint(any, val));
  EXPECT_FALSE(is_sub_constraint(any, box));
  EXPECT_FALSE(is_sub_constraint(any, tag));
  EXPECT_FALSE(is_sub_constraint(any, read));
  EXPECT_FALSE(is_sub_constraint(any, send));
  EXPECT_FALSE(is_sub_constraint(any, share));
  EXPECT_FALSE(is_sub_constraint(any, alias));
  EXPECT_TRUE(is_sub_constraint(any, any));
}

TEST_F(CapTest, SubBoundConcrete)
{
  // If either cap is a specific cap:
  // Every possible instantiation of sub must be a subtype of every possible
  // instantiation of super.
  token_id caps[] = { iso, trn, ref, val, box, tag };
  int num_caps = sizeof(caps) / sizeof(token_id);
  for (int i = 0; i < num_caps; i++) {
    for (int j = 0; j < num_caps; j++) {
      ASSERT_EQ(is_sub_bound(caps[i], none, caps[j], none),
                   is_sub(caps[i], none, caps[j], none));
      ASSERT_EQ(is_sub_bound(caps[i], hat, caps[j], none),
                   is_sub(caps[i], hat, caps[j], none));
      ASSERT_EQ(is_sub_bound(caps[i], none, caps[j], hat),
                   is_sub(caps[i], none, caps[j], hat));
      ASSERT_EQ(is_sub_bound(caps[i], hat, caps[j], hat),
                   is_sub(caps[i], hat, caps[j], hat));
    }
  }
}

TEST_F(CapTest, SubBound)
{
  //
  // If both caps are generic caps,
  // we try to check aliasing and viewpoint adaptation
  // knowing that it comes from the original constraint
  // but the rules are fairly ad-hoc and subject to change

  // #read {ref, val, box}
  EXPECT_FALSE(is_sub_bound(read, none, iso, none));
  EXPECT_FALSE(is_sub_bound(read, none, trn, none));
  EXPECT_FALSE(is_sub_bound(read, none, ref, none));
  EXPECT_FALSE(is_sub_bound(read, none, val, none));
  EXPECT_TRUE(is_sub_bound(read, none, box, none));
  EXPECT_TRUE(is_sub_bound(read, none, tag, none));
  EXPECT_TRUE(is_sub_bound(read, none, read, none));
  EXPECT_FALSE(is_sub_bound(read, none, send, none));
  EXPECT_TRUE(is_sub_bound(read, none, share, none));
  EXPECT_TRUE(is_sub_bound(read, none, alias, none));
  EXPECT_FALSE(is_sub_bound(read, none, any, none));

  // #send {iso, val, tag}
  EXPECT_FALSE(is_sub_bound(send, none, iso, none));
  EXPECT_FALSE(is_sub_bound(send, none, trn, none));
  EXPECT_FALSE(is_sub_bound(send, none, ref, none));
  EXPECT_FALSE(is_sub_bound(send, none, val, none));
  EXPECT_FALSE(is_sub_bound(send, none, box, none));
  EXPECT_TRUE(is_sub_bound(send, none, tag, none));
  EXPECT_TRUE(is_sub_bound(send, none, read, none));
  EXPECT_TRUE(is_sub_bound(send, none, send, none));
  EXPECT_TRUE(is_sub_bound(send, none, share, none));
  EXPECT_TRUE(is_sub_bound(send, none, alias, none));
  EXPECT_TRUE(is_sub_bound(send, none, any, none));

  // #share {val, tag}
  EXPECT_FALSE(is_sub_bound(share, none, iso, none));
  EXPECT_FALSE(is_sub_bound(share, none, trn, none));
  EXPECT_FALSE(is_sub_bound(share, none, ref, none));
  EXPECT_FALSE(is_sub_bound(share, none, val, none));
  EXPECT_FALSE(is_sub_bound(share, none, box, none));
  EXPECT_TRUE(is_sub_bound(share, none, tag, none));
  EXPECT_FALSE(is_sub_bound(share, none, read, none));
  EXPECT_FALSE(is_sub_bound(share, none, send, none));
  EXPECT_TRUE(is_sub_bound(share, none, share, none));
  EXPECT_FALSE(is_sub_bound(share, none, alias, none));
  EXPECT_FALSE(is_sub_bound(share, none, any, none));

  // #alias {ref, val, box, tag}
  EXPECT_FALSE(is_sub_bound(alias, none, iso, none));
  EXPECT_FALSE(is_sub_bound(alias, none, trn, none));
  EXPECT_FALSE(is_sub_bound(alias, none, ref, none));
  EXPECT_FALSE(is_sub_bound(alias, none, val, none));
  EXPECT_FALSE(is_sub_bound(alias, none, box, none));
  EXPECT_TRUE(is_sub_bound(alias, none, tag, none));
  EXPECT_TRUE(is_sub_bound(alias, none, read, none));
  EXPECT_FALSE(is_sub_bound(alias, none, send, none));
  EXPECT_TRUE(is_sub_bound(alias, none, share, none));
  EXPECT_TRUE(is_sub_bound(alias, none, alias, none));
  EXPECT_FALSE(is_sub_bound(alias, none, any, none));

  // #any {iso, trn, ref, val, box, tag}
  EXPECT_FALSE(is_sub_bound(any, none, iso, none));
  EXPECT_FALSE(is_sub_bound(any, none, trn, none));
  EXPECT_FALSE(is_sub_bound(any, none, ref, none));
  EXPECT_FALSE(is_sub_bound(any, none, val, none));
  EXPECT_FALSE(is_sub_bound(any, none, box, none));
  EXPECT_TRUE(is_sub_bound(any, none, tag, none));
  EXPECT_TRUE(is_sub_bound(any, none, read, none));
  EXPECT_TRUE(is_sub_bound(any, none, send, none));
  EXPECT_TRUE(is_sub_bound(any, none, share, none));
  EXPECT_TRUE(is_sub_bound(any, none, alias, none));
  EXPECT_TRUE(is_sub_bound(any, none, any, none));
}

TEST_F(CapTest, Compat)
{
  // Every possible instantiation of left must be compatible with every possible
  // instantiation of right.

  // iso
  EXPECT_TRUE(is_compat(iso, iso));
  EXPECT_FALSE(is_compat(iso, trn));
  EXPECT_FALSE(is_compat(iso, ref));
  EXPECT_FALSE(is_compat(iso, val));
  EXPECT_FALSE(is_compat(iso, box));
  EXPECT_TRUE(is_compat(iso, tag));
  EXPECT_FALSE(is_compat(iso, read));
  EXPECT_FALSE(is_compat(iso, send));
  EXPECT_FALSE(is_compat(iso, share));
  EXPECT_FALSE(is_compat(iso, alias));
  EXPECT_FALSE(is_compat(iso, any));

  // trn
  EXPECT_FALSE(is_compat(trn, iso));
  EXPECT_TRUE(is_compat(trn, trn));
  EXPECT_FALSE(is_compat(trn, ref));
  EXPECT_FALSE(is_compat(trn, val));
  EXPECT_TRUE(is_compat(trn, box));
  EXPECT_TRUE(is_compat(trn, tag));
  EXPECT_FALSE(is_compat(trn, read));
  EXPECT_FALSE(is_compat(trn, send));
  EXPECT_FALSE(is_compat(trn, share));
  EXPECT_FALSE(is_compat(trn, alias));
  EXPECT_FALSE(is_compat(trn, any));

  // ref
  EXPECT_FALSE(is_compat(ref, iso));
  EXPECT_FALSE(is_compat(ref, trn));
  EXPECT_TRUE(is_compat(ref, ref));
  EXPECT_FALSE(is_compat(ref, val));
  EXPECT_TRUE(is_compat(ref, box));
  EXPECT_TRUE(is_compat(ref, tag));
  EXPECT_FALSE(is_compat(ref, read));
  EXPECT_FALSE(is_compat(ref, send));
  EXPECT_FALSE(is_compat(ref, share));
  EXPECT_FALSE(is_compat(ref, alias));
  EXPECT_FALSE(is_compat(ref, any));

  // val
  EXPECT_FALSE(is_compat(val, iso));
  EXPECT_FALSE(is_compat(val, trn));
  EXPECT_FALSE(is_compat(val, ref));
  EXPECT_TRUE(is_compat(val, val));
  EXPECT_TRUE(is_compat(val, box));
  EXPECT_TRUE(is_compat(val, tag));
  EXPECT_FALSE(is_compat(val, read));
  EXPECT_FALSE(is_compat(val, send));
  EXPECT_TRUE(is_compat(val, share));
  EXPECT_FALSE(is_compat(val, alias));
  EXPECT_FALSE(is_compat(val, any));

  // box
  EXPECT_FALSE(is_compat(box, iso));
  EXPECT_TRUE(is_compat(box, trn));
  EXPECT_TRUE(is_compat(box, ref));
  EXPECT_TRUE(is_compat(box, val));
  EXPECT_TRUE(is_compat(box, box));
  EXPECT_TRUE(is_compat(box, tag));
  EXPECT_TRUE(is_compat(box, read));
  EXPECT_FALSE(is_compat(box, send));
  EXPECT_TRUE(is_compat(box, share));
  EXPECT_TRUE(is_compat(box, alias));
  EXPECT_FALSE(is_compat(box, any));

  // tag
  EXPECT_TRUE(is_compat(tag, iso));
  EXPECT_TRUE(is_compat(tag, trn));
  EXPECT_TRUE(is_compat(tag, ref));
  EXPECT_TRUE(is_compat(tag, val));
  EXPECT_TRUE(is_compat(tag, box));
  EXPECT_TRUE(is_compat(tag, tag));
  EXPECT_TRUE(is_compat(tag, read));
  EXPECT_TRUE(is_compat(tag, send));
  EXPECT_TRUE(is_compat(tag, share));
  EXPECT_TRUE(is_compat(tag, alias));
  EXPECT_TRUE(is_compat(tag, any));

  // #read {ref, val, box}
  EXPECT_FALSE(is_compat(read, iso));
  EXPECT_FALSE(is_compat(read, trn));
  EXPECT_FALSE(is_compat(read, ref));
  EXPECT_FALSE(is_compat(read, val));
  EXPECT_TRUE(is_compat(read, box));
  EXPECT_TRUE(is_compat(read, tag));
  EXPECT_TRUE(is_compat(read, read));
  EXPECT_FALSE(is_compat(read, send));
  EXPECT_FALSE(is_compat(read, share));
  EXPECT_FALSE(is_compat(read, alias));
  EXPECT_FALSE(is_compat(read, any));

  // #send {iso, val, tag}
  EXPECT_FALSE(is_compat(send, iso));
  EXPECT_FALSE(is_compat(send, trn));
  EXPECT_FALSE(is_compat(send, ref));
  EXPECT_FALSE(is_compat(send, val));
  EXPECT_FALSE(is_compat(send, box));
  EXPECT_TRUE(is_compat(send, tag));
  EXPECT_FALSE(is_compat(send, read));
  EXPECT_FALSE(is_compat(send, send));
  EXPECT_FALSE(is_compat(send, share));
  EXPECT_FALSE(is_compat(send, alias));
  EXPECT_FALSE(is_compat(send, any));

  // #share {val, tag}
  EXPECT_FALSE(is_compat(share, iso));
  EXPECT_FALSE(is_compat(share, trn));
  EXPECT_FALSE(is_compat(share, ref));
  EXPECT_TRUE(is_compat(share, val));
  EXPECT_TRUE(is_compat(share, box));
  EXPECT_TRUE(is_compat(share, tag));
  EXPECT_FALSE(is_compat(share, read));
  EXPECT_FALSE(is_compat(share, send));
  EXPECT_TRUE(is_compat(share, share));
  EXPECT_FALSE(is_compat(share, alias));
  EXPECT_FALSE(is_compat(share, any));

  // #alias {ref, val, box, tag}
  EXPECT_FALSE(is_compat(alias, iso));
  EXPECT_FALSE(is_compat(alias, trn));
  EXPECT_FALSE(is_compat(alias, ref));
  EXPECT_FALSE(is_compat(alias, val));
  EXPECT_TRUE(is_compat(alias, box));
  EXPECT_TRUE(is_compat(alias, tag));
  EXPECT_FALSE(is_compat(alias, read));
  EXPECT_FALSE(is_compat(alias, send));
  EXPECT_FALSE(is_compat(alias, share));
  EXPECT_TRUE(is_compat(alias, alias));
  EXPECT_TRUE(is_compat(alias, any)); // same source and x is compatible with !x

  // #any {iso, trn, ref, val, box, tag}
  EXPECT_FALSE(is_compat(any, iso));
  EXPECT_FALSE(is_compat(any, trn));
  EXPECT_FALSE(is_compat(any, ref));
  EXPECT_FALSE(is_compat(any, val));
  EXPECT_FALSE(is_compat(any, box));
  EXPECT_TRUE(is_compat(any, tag));
  EXPECT_FALSE(is_compat(any, read));
  EXPECT_FALSE(is_compat(any, send));
  EXPECT_FALSE(is_compat(any, share));
  EXPECT_TRUE(is_compat(any, alias));
  EXPECT_TRUE(is_compat(any, any));
}

TEST_F(CapTest, CompatEphemeral)
{
  const token_id aliased = TK_ALIASED;
  const token_id all_caps[] = {
    iso, trn, ref, val, box, tag, read, send, share, alias, any
  };
  const token_id all_ephs[] = { none, hat, aliased };

  auto is_unique_ephemeral = [](token_id cap, token_id eph) -> bool
  {
    return (eph == hat) &&
      ((cap == iso) || (cap == trn) || (cap == send) || (cap == any));
  };

  auto normalize_cap = [](token_id cap, token_id eph) -> token_id
  {
    if(eph != TK_ALIASED)
      return cap;

    switch(cap)
    {
      case TK_ISO: return TK_TAG;
      case TK_TRN: return TK_BOX;
      case TK_CAP_SEND: return TK_CAP_SHARE;
      case TK_CAP_ANY: return TK_CAP_ALIAS;
      default: return cap;
    }
  };

  for(token_id l_cap : all_caps)
  {
    for(token_id l_eph : all_ephs)
    {
      token_id l_norm = normalize_cap(l_cap, l_eph);

      for(token_id r_cap : all_caps)
      {
        for(token_id r_eph : all_ephs)
        {
          token_id r_norm = normalize_cap(r_cap, r_eph);
          bool base = is_cap_compat_cap(l_norm, none, r_norm, none, false);

          for(bool allow_ephemeral : { false, true })
          {
            bool lr = is_cap_compat_cap(
              l_cap, l_eph, r_cap, r_eph, allow_ephemeral);
            bool rl = is_cap_compat_cap(
              r_cap, r_eph, l_cap, l_eph, allow_ephemeral);
            EXPECT_EQ(lr, rl)
              << "asymmetric for (" << token_id_desc(l_cap) << " "
              << token_id_desc(l_eph) << ", " << token_id_desc(r_cap) << " "
              << token_id_desc(r_eph) << ") allow_ephemeral="
              << allow_ephemeral;
          }

          bool with_eph = is_cap_compat_cap(l_cap, l_eph, r_cap, r_eph, true);
          EXPECT_EQ(with_eph, base)
            << "allow_ephemeral=true mismatch for (" << token_id_desc(l_cap)
            << " " << token_id_desc(l_eph) << ", " << token_id_desc(r_cap)
            << " " << token_id_desc(r_eph) << ")";

          bool without_eph = is_cap_compat_cap(
            l_cap, l_eph, r_cap, r_eph, false);
          bool expected_without =
            (is_unique_ephemeral(l_cap, l_eph) ||
             is_unique_ephemeral(r_cap, r_eph))
              ? false
              : base;
          EXPECT_EQ(without_eph, expected_without)
            << "allow_ephemeral=false mismatch for (" << token_id_desc(l_cap)
            << " " << token_id_desc(l_eph) << ", " << token_id_desc(r_cap)
            << " " << token_id_desc(r_eph) << ")";
        }
      }
    }
  }

  EXPECT_TRUE(is_cap_compat_cap(iso, hat, iso, hat, true));
  EXPECT_TRUE(is_cap_compat_cap(iso, hat, iso, none, true));
  EXPECT_TRUE(is_cap_compat_cap(trn, hat, trn, hat, true));
  EXPECT_TRUE(is_cap_compat_cap(trn, hat, trn, none, true));
  EXPECT_TRUE(is_cap_compat_cap(any, hat, any, hat, true));
  EXPECT_FALSE(is_cap_compat_cap(iso, hat, val, none, true));
  EXPECT_FALSE(is_cap_compat_cap(trn, hat, val, none, true));

  EXPECT_FALSE(is_cap_compat_cap(iso, hat, iso, hat, false));
  EXPECT_FALSE(is_cap_compat_cap(iso, hat, iso, none, false));
  EXPECT_FALSE(is_cap_compat_cap(trn, hat, trn, hat, false));
  EXPECT_FALSE(is_cap_compat_cap(trn, hat, trn, none, false));
  EXPECT_FALSE(is_cap_compat_cap(any, hat, any, hat, false));
  EXPECT_FALSE(is_cap_compat_cap(any, hat, any, none, false));
  EXPECT_FALSE(is_cap_compat_cap(send, hat, tag, none, false));
}
TEST_F(CapTest, ViewpointLower)
{
  // iso->
  ASSERT_EQ(lower_viewpoint(iso, iso), iso);
  ASSERT_EQ(lower_viewpoint(iso, trn), iso);
  ASSERT_EQ(lower_viewpoint(iso, ref), iso);
  ASSERT_EQ(lower_viewpoint(iso, val), val);
  ASSERT_EQ(lower_viewpoint(iso, box), tag);
  ASSERT_EQ(lower_viewpoint(iso, tag), tag);

  // trn->
  ASSERT_EQ(lower_viewpoint(trn, iso), iso);
  ASSERT_EQ(lower_viewpoint(trn, trn), trn);
  ASSERT_EQ(lower_viewpoint(trn, ref), trn);
  ASSERT_EQ(lower_viewpoint(trn, val), val);
  ASSERT_EQ(lower_viewpoint(trn, box), box);
  ASSERT_EQ(lower_viewpoint(trn, tag), tag);

  // ref->
  ASSERT_EQ(lower_viewpoint(ref, iso), iso);
  ASSERT_EQ(lower_viewpoint(ref, trn), trn);
  ASSERT_EQ(lower_viewpoint(ref, ref), ref);
  ASSERT_EQ(lower_viewpoint(ref, val), val);
  ASSERT_EQ(lower_viewpoint(ref, box), box);
  ASSERT_EQ(lower_viewpoint(ref, tag), tag);

  // val->
  ASSERT_EQ(lower_viewpoint(val, iso), val);
  ASSERT_EQ(lower_viewpoint(val, trn), val);
  ASSERT_EQ(lower_viewpoint(val, ref), val);
  ASSERT_EQ(lower_viewpoint(val, val), val);
  ASSERT_EQ(lower_viewpoint(val, box), val);
  ASSERT_EQ(lower_viewpoint(val, tag), tag);

  // box->
  ASSERT_EQ(lower_viewpoint(box, iso), tag);
  ASSERT_EQ(lower_viewpoint(box, trn), box);
  ASSERT_EQ(lower_viewpoint(box, ref), box);
  ASSERT_EQ(lower_viewpoint(box, val), val);
  ASSERT_EQ(lower_viewpoint(box, box), box);
  ASSERT_EQ(lower_viewpoint(box, tag), tag);
}
TEST_F(CapTest, ViewpointUpper)
{
  // iso->
  ASSERT_EQ(upper_viewpoint(iso, iso), iso);
  ASSERT_EQ(upper_viewpoint(iso, trn), iso);
  ASSERT_EQ(upper_viewpoint(iso, ref), iso);
  ASSERT_EQ(upper_viewpoint(iso, val), val);
  ASSERT_EQ(upper_viewpoint(iso, box), tag);
  ASSERT_EQ(upper_viewpoint(iso, tag), tag);

  // trn->
  ASSERT_EQ(upper_viewpoint(trn, iso), iso);
  ASSERT_EQ(upper_viewpoint(trn, trn), trn);
  ASSERT_EQ(upper_viewpoint(trn, ref), trn);
  ASSERT_EQ(upper_viewpoint(trn, val), val);
  ASSERT_EQ(upper_viewpoint(trn, box), box);
  ASSERT_EQ(upper_viewpoint(trn, tag), tag);

  // ref->
  ASSERT_EQ(upper_viewpoint(ref, iso), iso);
  ASSERT_EQ(upper_viewpoint(ref, trn), trn);
  ASSERT_EQ(upper_viewpoint(ref, ref), ref);
  ASSERT_EQ(upper_viewpoint(ref, val), val);
  ASSERT_EQ(upper_viewpoint(ref, box), box);
  ASSERT_EQ(upper_viewpoint(ref, tag), tag);

  // val->
  ASSERT_EQ(upper_viewpoint(val, iso), val);
  ASSERT_EQ(upper_viewpoint(val, trn), val);
  ASSERT_EQ(upper_viewpoint(val, ref), val);
  ASSERT_EQ(upper_viewpoint(val, val), val);
  ASSERT_EQ(upper_viewpoint(val, box), val);
  ASSERT_EQ(upper_viewpoint(val, tag), tag);

  // box->
  ASSERT_EQ(upper_viewpoint(box, iso), tag);
  ASSERT_EQ(upper_viewpoint(box, trn), box);
  ASSERT_EQ(upper_viewpoint(box, ref), box);
  ASSERT_EQ(upper_viewpoint(box, val), val);
  ASSERT_EQ(upper_viewpoint(box, box), box);
  ASSERT_EQ(upper_viewpoint(box, tag), tag);
}

// Exhaustive viewpoint adaptation tests covering ephemeral origins and
// verifying both result cap and result ephemeral marker.

#define EXPECT_VP(func, l_cap, l_eph, r_cap, r_eph, exp_cap, exp_eph) \
  do { \
    viewpoint_result _r = func(l_cap, l_eph, r_cap, r_eph); \
    EXPECT_TRUE(_r.defined) << \
      "Expected defined result for " #func "(" \
      #l_cap ", " #l_eph ", " #r_cap ", " #r_eph ")"; \
    EXPECT_EQ(_r.cap, exp_cap) << \
      "Cap mismatch for " #func "(" \
      #l_cap ", " #l_eph ", " #r_cap ", " #r_eph "): " \
      "got " << token_id_desc(_r.cap) << \
      " expected " << token_id_desc(exp_cap); \
    EXPECT_EQ(_r.eph, exp_eph) << \
      "Eph mismatch for " #func "(" \
      #l_cap ", " #l_eph ", " #r_cap ", " #r_eph "): " \
      "got " << token_id_desc(_r.eph) << \
      " expected " << token_id_desc(exp_eph); \
  } while(0)

#define EXPECT_VP_UNDEF(func, l_cap, l_eph, r_cap, r_eph) \
  do { \
    viewpoint_result _r = func(l_cap, l_eph, r_cap, r_eph); \
    EXPECT_FALSE(_r.defined) << \
      "Expected undefined result for " #func "(" \
      #l_cap ", " #l_eph ", " #r_cap ", " #r_eph ")"; \
  } while(0)

TEST_F(CapTest, ViewpointUpperFull)
{
  // iso^ (ephemeral iso) as origin
  EXPECT_VP(upper_viewpoint_full, iso, hat, iso, none, iso, hat);
  EXPECT_VP(upper_viewpoint_full, iso, hat, trn, none, iso, hat);
  EXPECT_VP(upper_viewpoint_full, iso, hat, ref, none, iso, hat);
  EXPECT_VP(upper_viewpoint_full, iso, hat, val, none, val, none);
  EXPECT_VP(upper_viewpoint_full, iso, hat, box, none, val, none);
  EXPECT_VP(upper_viewpoint_full, iso, hat, tag, none, tag, none);

  // iso (non-ephemeral) as origin
  EXPECT_VP(upper_viewpoint_full, iso, none, iso, none, iso, none);
  EXPECT_VP(upper_viewpoint_full, iso, none, trn, none, iso, none);
  EXPECT_VP(upper_viewpoint_full, iso, none, ref, none, iso, none);
  EXPECT_VP(upper_viewpoint_full, iso, none, val, none, val, none);
  EXPECT_VP(upper_viewpoint_full, iso, none, box, none, tag, none);
  EXPECT_VP(upper_viewpoint_full, iso, none, tag, none, tag, none);

  // trn^ (ephemeral trn) as origin
  EXPECT_VP(upper_viewpoint_full, trn, hat, iso, none, iso, hat);
  EXPECT_VP(upper_viewpoint_full, trn, hat, trn, none, trn, hat);
  EXPECT_VP(upper_viewpoint_full, trn, hat, ref, none, trn, hat);
  EXPECT_VP(upper_viewpoint_full, trn, hat, val, none, val, none);
  EXPECT_VP(upper_viewpoint_full, trn, hat, box, none, val, none);
  EXPECT_VP(upper_viewpoint_full, trn, hat, tag, none, tag, none);

  // trn (non-ephemeral) as origin
  EXPECT_VP(upper_viewpoint_full, trn, none, iso, none, iso, none);
  EXPECT_VP(upper_viewpoint_full, trn, none, trn, none, trn, none);
  EXPECT_VP(upper_viewpoint_full, trn, none, ref, none, trn, none);
  EXPECT_VP(upper_viewpoint_full, trn, none, val, none, val, none);
  EXPECT_VP(upper_viewpoint_full, trn, none, box, none, box, none);
  EXPECT_VP(upper_viewpoint_full, trn, none, tag, none, tag, none);

  // ref as origin (ref^ == ref, so no separate ephemeral test)
  EXPECT_VP(upper_viewpoint_full, ref, none, iso, none, iso, none);
  EXPECT_VP(upper_viewpoint_full, ref, none, trn, none, trn, none);
  EXPECT_VP(upper_viewpoint_full, ref, none, ref, none, ref, none);
  EXPECT_VP(upper_viewpoint_full, ref, none, val, none, val, none);
  EXPECT_VP(upper_viewpoint_full, ref, none, box, none, box, none);
  EXPECT_VP(upper_viewpoint_full, ref, none, tag, none, tag, none);

  // val as origin
  EXPECT_VP(upper_viewpoint_full, val, none, iso, none, val, none);
  EXPECT_VP(upper_viewpoint_full, val, none, trn, none, val, none);
  EXPECT_VP(upper_viewpoint_full, val, none, ref, none, val, none);
  EXPECT_VP(upper_viewpoint_full, val, none, val, none, val, none);
  EXPECT_VP(upper_viewpoint_full, val, none, box, none, val, none);
  EXPECT_VP(upper_viewpoint_full, val, none, tag, none, tag, none);

  // box as origin
  EXPECT_VP(upper_viewpoint_full, box, none, iso, none, tag, none);
  EXPECT_VP(upper_viewpoint_full, box, none, trn, none, box, none);
  EXPECT_VP(upper_viewpoint_full, box, none, ref, none, box, none);
  EXPECT_VP(upper_viewpoint_full, box, none, val, none, val, none);
  EXPECT_VP(upper_viewpoint_full, box, none, box, none, box, none);
  EXPECT_VP(upper_viewpoint_full, box, none, tag, none, tag, none);

  // tag as origin — undefined (can't read through tag)
  EXPECT_VP_UNDEF(upper_viewpoint_full, tag, none, iso, none);
  EXPECT_VP_UNDEF(upper_viewpoint_full, tag, none, trn, none);
  EXPECT_VP_UNDEF(upper_viewpoint_full, tag, none, ref, none);
  EXPECT_VP_UNDEF(upper_viewpoint_full, tag, none, val, none);
  EXPECT_VP_UNDEF(upper_viewpoint_full, tag, none, box, none);
  EXPECT_VP_UNDEF(upper_viewpoint_full, tag, none, tag, none);
}

TEST_F(CapTest, ViewpointLowerFull)
{
  // iso^ (ephemeral iso) as origin
  EXPECT_VP(lower_viewpoint_full, iso, hat, iso, none, iso, hat);
  EXPECT_VP(lower_viewpoint_full, iso, hat, trn, none, iso, hat);
  EXPECT_VP(lower_viewpoint_full, iso, hat, ref, none, iso, hat);
  EXPECT_VP(lower_viewpoint_full, iso, hat, val, none, val, none);
  EXPECT_VP(lower_viewpoint_full, iso, hat, box, none, val, none);
  EXPECT_VP(lower_viewpoint_full, iso, hat, tag, none, tag, none);

  // iso (non-ephemeral) as origin
  EXPECT_VP(lower_viewpoint_full, iso, none, iso, none, iso, none);
  EXPECT_VP(lower_viewpoint_full, iso, none, trn, none, iso, none);
  EXPECT_VP(lower_viewpoint_full, iso, none, ref, none, iso, none);
  EXPECT_VP(lower_viewpoint_full, iso, none, val, none, val, none);
  EXPECT_VP(lower_viewpoint_full, iso, none, box, none, tag, none);
  EXPECT_VP(lower_viewpoint_full, iso, none, tag, none, tag, none);

  // trn^ (ephemeral trn) as origin
  EXPECT_VP(lower_viewpoint_full, trn, hat, iso, none, iso, hat);
  EXPECT_VP(lower_viewpoint_full, trn, hat, trn, none, trn, hat);
  EXPECT_VP(lower_viewpoint_full, trn, hat, ref, none, trn, hat);
  EXPECT_VP(lower_viewpoint_full, trn, hat, val, none, val, none);
  EXPECT_VP(lower_viewpoint_full, trn, hat, box, none, val, none);
  EXPECT_VP(lower_viewpoint_full, trn, hat, tag, none, tag, none);

  // trn (non-ephemeral) as origin
  EXPECT_VP(lower_viewpoint_full, trn, none, iso, none, iso, none);
  EXPECT_VP(lower_viewpoint_full, trn, none, trn, none, trn, none);
  EXPECT_VP(lower_viewpoint_full, trn, none, ref, none, trn, none);
  EXPECT_VP(lower_viewpoint_full, trn, none, val, none, val, none);
  EXPECT_VP(lower_viewpoint_full, trn, none, box, none, box, none);
  EXPECT_VP(lower_viewpoint_full, trn, none, tag, none, tag, none);

  // ref as origin
  EXPECT_VP(lower_viewpoint_full, ref, none, iso, none, iso, none);
  EXPECT_VP(lower_viewpoint_full, ref, none, trn, none, trn, none);
  EXPECT_VP(lower_viewpoint_full, ref, none, ref, none, ref, none);
  EXPECT_VP(lower_viewpoint_full, ref, none, val, none, val, none);
  EXPECT_VP(lower_viewpoint_full, ref, none, box, none, box, none);
  EXPECT_VP(lower_viewpoint_full, ref, none, tag, none, tag, none);

  // val as origin
  EXPECT_VP(lower_viewpoint_full, val, none, iso, none, val, none);
  EXPECT_VP(lower_viewpoint_full, val, none, trn, none, val, none);
  EXPECT_VP(lower_viewpoint_full, val, none, ref, none, val, none);
  EXPECT_VP(lower_viewpoint_full, val, none, val, none, val, none);
  EXPECT_VP(lower_viewpoint_full, val, none, box, none, val, none);
  EXPECT_VP(lower_viewpoint_full, val, none, tag, none, tag, none);

  // box as origin
  EXPECT_VP(lower_viewpoint_full, box, none, iso, none, tag, none);
  EXPECT_VP(lower_viewpoint_full, box, none, trn, none, box, none);
  EXPECT_VP(lower_viewpoint_full, box, none, ref, none, box, none);
  EXPECT_VP(lower_viewpoint_full, box, none, val, none, val, none);
  EXPECT_VP(lower_viewpoint_full, box, none, box, none, box, none);
  EXPECT_VP(lower_viewpoint_full, box, none, tag, none, tag, none);

  // tag as origin — undefined
  EXPECT_VP_UNDEF(lower_viewpoint_full, tag, none, iso, none);
  EXPECT_VP_UNDEF(lower_viewpoint_full, tag, none, trn, none);
  EXPECT_VP_UNDEF(lower_viewpoint_full, tag, none, ref, none);
  EXPECT_VP_UNDEF(lower_viewpoint_full, tag, none, val, none);
  EXPECT_VP_UNDEF(lower_viewpoint_full, tag, none, box, none);
  EXPECT_VP_UNDEF(lower_viewpoint_full, tag, none, tag, none);
}

TEST_F(CapTest, ViewpointUpperRead)
{
  // #read = {ref, val, box}
  ASSERT_EQ(upper_viewpoint(read, iso), tag);   // {iso, val, tag}
  ASSERT_EQ(upper_viewpoint(read, trn), box);   // {trn, val, box}
  ASSERT_EQ(upper_viewpoint(read, ref), box);   // {ref, val, box}
  ASSERT_EQ(upper_viewpoint(read, val), val);   // {val, val, val}
  ASSERT_EQ(upper_viewpoint(read, box), box);   // {box, val, box}
  ASSERT_EQ(upper_viewpoint(read, tag), tag);   // {tag, tag, tag}
}

TEST_F(CapTest, ViewpointLowerRead)
{
  // #read = {ref, val, box}
  ASSERT_EQ(lower_viewpoint(read, iso), send);  // {iso, val, tag} = #send
  EXPECT_VP_UNDEF(lower_viewpoint_full, read, none, trn, none); // {trn, val, box}: no valid lower
  ASSERT_EQ(lower_viewpoint(read, ref), read);  // {ref, val, box} = #read
  ASSERT_EQ(lower_viewpoint(read, val), val);   // {val}
  ASSERT_EQ(lower_viewpoint(read, box), val);   // {val, box}
  ASSERT_EQ(lower_viewpoint(read, tag), tag);   // {tag}
}

TEST_F(CapTest, ViewpointUpperGenericField)
{
  // iso origin: all generic fields produce result set {iso,val,tag} or subsets
  EXPECT_VP(upper_viewpoint_full, iso, none, read, none, tag, none);
  EXPECT_VP(upper_viewpoint_full, iso, none, send, none, send, none);
  EXPECT_VP(upper_viewpoint_full, iso, none, share, none, share, none);
  EXPECT_VP(upper_viewpoint_full, iso, none, alias, none, tag, none);
  EXPECT_VP(upper_viewpoint_full, iso, none, any, none, tag, none);

  // iso^ origin
  EXPECT_VP(upper_viewpoint_full, iso, hat, read, none, val, none);
  EXPECT_VP(upper_viewpoint_full, iso, hat, send, none, send, hat);
  EXPECT_VP(upper_viewpoint_full, iso, hat, share, none, share, none);
  EXPECT_VP(upper_viewpoint_full, iso, hat, alias, none, tag, none);
  EXPECT_VP(upper_viewpoint_full, iso, hat, any, none, tag, none);

  // trn origin
  EXPECT_VP(upper_viewpoint_full, trn, none, read, none, box, none);
  EXPECT_VP(upper_viewpoint_full, trn, none, send, none, send, none);
  EXPECT_VP(upper_viewpoint_full, trn, none, share, none, share, none);
  EXPECT_VP(upper_viewpoint_full, trn, none, alias, none, tag, none);
  EXPECT_VP(upper_viewpoint_full, trn, none, any, none, tag, none);

  // trn^ origin
  EXPECT_VP(upper_viewpoint_full, trn, hat, read, none, val, none);
  EXPECT_VP(upper_viewpoint_full, trn, hat, send, none, send, hat);
  EXPECT_VP(upper_viewpoint_full, trn, hat, share, none, share, none);
  EXPECT_VP(upper_viewpoint_full, trn, hat, alias, none, tag, none);
  EXPECT_VP(upper_viewpoint_full, trn, hat, any, none, tag, none);

  // ref origin: identity
  EXPECT_VP(upper_viewpoint_full, ref, none, read, none, read, none);
  EXPECT_VP(upper_viewpoint_full, ref, none, send, none, send, none);
  EXPECT_VP(upper_viewpoint_full, ref, none, share, none, share, none);
  EXPECT_VP(upper_viewpoint_full, ref, none, alias, none, alias, none);
  EXPECT_VP(upper_viewpoint_full, ref, none, any, none, any, none);

  // val origin: all generic fields collapse to #share or val
  EXPECT_VP(upper_viewpoint_full, val, none, read, none, val, none);
  EXPECT_VP(upper_viewpoint_full, val, none, send, none, share, none);
  EXPECT_VP(upper_viewpoint_full, val, none, share, none, share, none);
  EXPECT_VP(upper_viewpoint_full, val, none, alias, none, share, none);
  EXPECT_VP(upper_viewpoint_full, val, none, any, none, share, none);

  // box origin
  EXPECT_VP(upper_viewpoint_full, box, none, read, none, box, none);
  EXPECT_VP(upper_viewpoint_full, box, none, send, none, tag, none);
  EXPECT_VP(upper_viewpoint_full, box, none, share, none, share, none);
  EXPECT_VP(upper_viewpoint_full, box, none, alias, none, tag, none);
  EXPECT_VP(upper_viewpoint_full, box, none, any, none, tag, none);

  // tag origin: no viewpoint through tag
  EXPECT_VP_UNDEF(upper_viewpoint_full, tag, none, read, none);
  EXPECT_VP_UNDEF(upper_viewpoint_full, tag, none, send, none);
  EXPECT_VP_UNDEF(upper_viewpoint_full, tag, none, share, none);
  EXPECT_VP_UNDEF(upper_viewpoint_full, tag, none, alias, none);
  EXPECT_VP_UNDEF(upper_viewpoint_full, tag, none, any, none);
}

TEST_F(CapTest, ViewpointLowerGenericField)
{
  // iso origin: result sets match #send or #share
  EXPECT_VP(lower_viewpoint_full, iso, none, read, none, send, none);
  EXPECT_VP(lower_viewpoint_full, iso, none, send, none, send, none);
  EXPECT_VP(lower_viewpoint_full, iso, none, share, none, share, none);
  EXPECT_VP(lower_viewpoint_full, iso, none, alias, none, send, none);
  EXPECT_VP(lower_viewpoint_full, iso, none, any, none, send, none);

  // iso^ origin
  EXPECT_VP(lower_viewpoint_full, iso, hat, read, none, send, hat);
  EXPECT_VP(lower_viewpoint_full, iso, hat, send, none, send, hat);
  EXPECT_VP(lower_viewpoint_full, iso, hat, share, none, share, none);
  EXPECT_VP(lower_viewpoint_full, iso, hat, alias, none, send, hat);
  EXPECT_VP(lower_viewpoint_full, iso, hat, any, none, send, hat);

  // trn origin
  EXPECT_VP(lower_viewpoint_full, trn, none, read, none, trn, hat);
  EXPECT_VP(lower_viewpoint_full, trn, none, send, none, send, none);
  EXPECT_VP(lower_viewpoint_full, trn, none, share, none, share, none);
  EXPECT_VP(lower_viewpoint_full, trn, none, alias, none, trn, hat);
  EXPECT_VP(lower_viewpoint_full, trn, none, any, none, iso, hat);

  // trn^ origin
  EXPECT_VP(lower_viewpoint_full, trn, hat, read, none, trn, hat);
  EXPECT_VP(lower_viewpoint_full, trn, hat, send, none, send, hat);
  EXPECT_VP(lower_viewpoint_full, trn, hat, share, none, share, none);
  EXPECT_VP(lower_viewpoint_full, trn, hat, alias, none, trn, hat);
  EXPECT_VP(lower_viewpoint_full, trn, hat, any, none, iso, hat);

  // ref origin: identity
  EXPECT_VP(lower_viewpoint_full, ref, none, read, none, read, none);
  EXPECT_VP(lower_viewpoint_full, ref, none, send, none, send, none);
  EXPECT_VP(lower_viewpoint_full, ref, none, share, none, share, none);
  EXPECT_VP(lower_viewpoint_full, ref, none, alias, none, alias, none);
  EXPECT_VP(lower_viewpoint_full, ref, none, any, none, any, none);

  // val origin: all generic fields collapse to #share or val
  EXPECT_VP(lower_viewpoint_full, val, none, read, none, val, none);
  EXPECT_VP(lower_viewpoint_full, val, none, send, none, share, none);
  EXPECT_VP(lower_viewpoint_full, val, none, share, none, share, none);
  EXPECT_VP(lower_viewpoint_full, val, none, alias, none, share, none);
  EXPECT_VP(lower_viewpoint_full, val, none, any, none, share, none);

  // box origin
  EXPECT_VP(lower_viewpoint_full, box, none, read, none, val, none);
  EXPECT_VP(lower_viewpoint_full, box, none, send, none, share, none);
  EXPECT_VP(lower_viewpoint_full, box, none, share, none, share, none);
  EXPECT_VP(lower_viewpoint_full, box, none, alias, none, val, none);
  EXPECT_VP(lower_viewpoint_full, box, none, any, none, val, none);

  // tag origin: no viewpoint through tag
  EXPECT_VP_UNDEF(lower_viewpoint_full, tag, none, read, none);
  EXPECT_VP_UNDEF(lower_viewpoint_full, tag, none, send, none);
  EXPECT_VP_UNDEF(lower_viewpoint_full, tag, none, share, none);
  EXPECT_VP_UNDEF(lower_viewpoint_full, tag, none, alias, none);
  EXPECT_VP_UNDEF(lower_viewpoint_full, tag, none, any, none);
}

TEST_F(CapTest, ViewpointUpperReadGenericField)
{
  EXPECT_VP(upper_viewpoint_full, read, none, read, none, box, none);
  EXPECT_VP(upper_viewpoint_full, read, none, send, none, tag, none);
  EXPECT_VP(upper_viewpoint_full, read, none, share, none, share, none);
  EXPECT_VP(upper_viewpoint_full, read, none, alias, none, tag, none);
  EXPECT_VP(upper_viewpoint_full, read, none, any, none, tag, none);
}

TEST_F(CapTest, ViewpointLowerReadGenericField)
{
  EXPECT_VP(lower_viewpoint_full, read, none, read, none, read, none);
  EXPECT_VP(lower_viewpoint_full, read, none, send, none, send, none);
  EXPECT_VP(lower_viewpoint_full, read, none, share, none, share, none);
  EXPECT_VP(lower_viewpoint_full, read, none, alias, none, alias, none);
  EXPECT_VP(lower_viewpoint_full, read, none, any, none, any, none);
}

// Verify that every upper bound satisfies the formal soundness criterion:
// upset(U) ⊆ ∩{upset(r_k)} where r_k are the concrete viewpoint results
// and upset(X) = {Y | X <: Y under is_cap_sub_cap}.
TEST_F(CapTest, ViewpointUpperSoundness)
{
  token_id origins[] = { iso, trn, ref, val, box };
  token_id origin_ephs[] = { none, hat };
  token_id fields[] = { read, send, share, alias, any };

  // All caps we check against (including ephemeral variants)
  struct cap_eph { token_id cap; token_id eph; };
  cap_eph all_caps[] = {
    {iso, none}, {iso, hat}, {trn, none}, {trn, hat},
    {ref, none}, {val, none}, {box, none}, {tag, none},
    {read, none}, {send, none}, {send, hat},
    {share, none}, {alias, none}, {any, none}, {any, hat}
  };
  int ncaps = sizeof(all_caps) / sizeof(all_caps[0]);

  for(auto origin : origins)
  {
    for(auto origin_eph : origin_ephs)
    {
      // Skip ephemeral for caps that don't support it
      if(origin_eph == hat && origin != iso && origin != trn)
        continue;

      for(auto field : fields)
      {
        viewpoint_result vp = upper_viewpoint_full(origin, origin_eph,
          field, none);
        if(!vp.defined)
          continue;

        // Compute upset of the returned bound
        bool u_super[15];
        for(int i = 0; i < ncaps; i++)
          u_super[i] = is_sub(vp.cap, vp.eph, all_caps[i].cap, all_caps[i].eph);

        // For each member of the generic field, compute concrete viewpoint
        // and intersect their upsets
        bool intersection[15];
        for(int i = 0; i < ncaps; i++)
          intersection[i] = true;

        token_id members[6];
        int nmembers = reify_cap_bounds(field, members);
        for(int m = 0; m < nmembers; m++)
        {
          viewpoint_result concrete = upper_viewpoint_full(origin, origin_eph,
            members[m], none);
          ASSERT_TRUE(concrete.defined) <<
            "Concrete viewpoint undefined for " <<
            token_id_desc(origin) << (origin_eph == hat ? "^" : "") <<
            " -> " << token_id_desc(members[m]);

          for(int i = 0; i < ncaps; i++)
          {
            if(!is_sub(concrete.cap, concrete.eph,
                       all_caps[i].cap, all_caps[i].eph))
              intersection[i] = false;
          }
        }

        // Verify: upset(U) ⊆ intersection
        for(int i = 0; i < ncaps; i++)
        {
          if(u_super[i] && !intersection[i])
          {
            FAIL() <<
              "Upper bound soundness violation: " <<
              token_id_desc(origin) << (origin_eph == hat ? "^" : "") <<
              " -> " << token_id_desc(field) <<
              ": upper=" << token_id_desc(vp.cap) <<
              (vp.eph == hat ? "^" : "") <<
              " has " << token_id_desc(all_caps[i].cap) <<
              (all_caps[i].eph == hat ? "^" : "") <<
              " in its upset, but not all concrete results do";
          }
        }
      }
    }
  }
}

// Verify that every lower bound satisfies the formal soundness criterion:
// downset(L) ⊆ ∩{downset(r_k)} where downset(X) = {Y | Y <: X}.
TEST_F(CapTest, ViewpointLowerSoundness)
{
  token_id origins[] = { iso, trn, ref, val, box };
  token_id origin_ephs[] = { none, hat };
  token_id fields[] = { read, send, share, alias, any };

  struct cap_eph { token_id cap; token_id eph; };
  cap_eph all_caps[] = {
    {iso, none}, {iso, hat}, {trn, none}, {trn, hat},
    {ref, none}, {val, none}, {box, none}, {tag, none},
    {read, none}, {send, none}, {send, hat},
    {share, none}, {alias, none}, {any, none}, {any, hat}
  };
  int ncaps = sizeof(all_caps) / sizeof(all_caps[0]);

  for(auto origin : origins)
  {
    for(auto origin_eph : origin_ephs)
    {
      if(origin_eph == hat && origin != iso && origin != trn)
        continue;

      for(auto field : fields)
      {
        viewpoint_result vp = lower_viewpoint_full(origin, origin_eph,
          field, none);
        if(!vp.defined)
          continue;

        // Compute downset of the returned bound
        bool l_sub[15];
        for(int i = 0; i < ncaps; i++)
          l_sub[i] = is_sub(all_caps[i].cap, all_caps[i].eph, vp.cap, vp.eph);

        // Intersect downsets of concrete results
        bool intersection[15];
        for(int i = 0; i < ncaps; i++)
          intersection[i] = true;

        token_id members[6];
        int nmembers = reify_cap_bounds(field, members);
        for(int m = 0; m < nmembers; m++)
        {
          viewpoint_result concrete = lower_viewpoint_full(origin, origin_eph,
            members[m], none);
          ASSERT_TRUE(concrete.defined) <<
            "Concrete viewpoint undefined for " <<
            token_id_desc(origin) << (origin_eph == hat ? "^" : "") <<
            " -> " << token_id_desc(members[m]);

          for(int i = 0; i < ncaps; i++)
          {
            if(!is_sub(all_caps[i].cap, all_caps[i].eph,
                       concrete.cap, concrete.eph))
              intersection[i] = false;
          }
        }

        // Verify: downset(L) ⊆ intersection
        for(int i = 0; i < ncaps; i++)
        {
          if(l_sub[i] && !intersection[i])
          {
            FAIL() <<
              "Lower bound soundness violation: " <<
              token_id_desc(origin) << (origin_eph == hat ? "^" : "") <<
              " -> " << token_id_desc(field) <<
              ": lower=" << token_id_desc(vp.cap) <<
              (vp.eph == hat ? "^" : "") <<
              " has " << token_id_desc(all_caps[i].cap) <<
              (all_caps[i].eph == hat ? "^" : "") <<
              " in its downset, but not all concrete results do";
          }
        }
      }
    }
  }
}

// Ephemeral origins with #read field produce tighter upper bounds
// because eph.box = val (not tag/box).
TEST_F(CapTest, ViewpointEphemeralReadFieldTightness)
{
  // iso^.{ref,val,box} = {iso^, val, val} = {iso^, val}
  // Upper should be val, not tag
  EXPECT_VP(upper_viewpoint_full, iso, hat, read, none, val, none);
  // Verify the concrete results that drive this
  EXPECT_VP(upper_viewpoint_full, iso, hat, ref, none, iso, hat);
  EXPECT_VP(upper_viewpoint_full, iso, hat, val, none, val, none);
  EXPECT_VP(upper_viewpoint_full, iso, hat, box, none, val, none);

  // trn^.{ref,val,box} = {trn^, val, val} = {trn^, val}
  // Upper should be val, not box
  EXPECT_VP(upper_viewpoint_full, trn, hat, read, none, val, none);
  EXPECT_VP(upper_viewpoint_full, trn, hat, ref, none, trn, hat);
  EXPECT_VP(upper_viewpoint_full, trn, hat, val, none, val, none);
  EXPECT_VP(upper_viewpoint_full, trn, hat, box, none, val, none);

  // Non-ephemeral iso/trn should still have the less-tight bounds
  // because iso.box = tag and trn.box = box
  EXPECT_VP(upper_viewpoint_full, iso, none, read, none, tag, none);
  EXPECT_VP(upper_viewpoint_full, trn, none, read, none, box, none);
}

// trn-origin lower bounds for #read/#alias/#any are ephemeral.
TEST_F(CapTest, ViewpointTrnLowerGenericBounds)
{
  // trn→#read: results {trn, val, box}
  // downset intersection (including ephemeral) = {iso^, trn^}
  // Tightest lower: trn^
  EXPECT_VP(lower_viewpoint_full, trn, none, read, none, trn, hat);
  EXPECT_VP(lower_viewpoint_full, trn, hat, read, none, trn, hat);

  // trn→#alias: results {trn, val, box, tag}
  // downset intersection = {iso^, trn^}
  // Tightest lower: trn^
  EXPECT_VP(lower_viewpoint_full, trn, none, alias, none, trn, hat);
  EXPECT_VP(lower_viewpoint_full, trn, hat, alias, none, trn, hat);

  // trn→#any: results {iso, trn, val, box, tag}
  // downset intersection = {iso^}
  // Tightest lower: iso^
  EXPECT_VP(lower_viewpoint_full, trn, none, any, none, iso, hat);
  EXPECT_VP(lower_viewpoint_full, trn, hat, any, none, iso, hat);

  // #send and #share should be unchanged
  EXPECT_VP(lower_viewpoint_full, trn, none, send, none, send, none);
  EXPECT_VP(lower_viewpoint_full, trn, none, share, none, share, none);
  EXPECT_VP(lower_viewpoint_full, trn, hat, send, none, send, hat);
  EXPECT_VP(lower_viewpoint_full, trn, hat, share, none, share, none);
}

// Non-ephemeral origins with non-#read generic fields retain
// the same bounds as the concrete-cap viewpoints.
TEST_F(CapTest, ViewpointNonEphemeralGenericFieldsUnchanged)
{
  // iso origin (non-eph)
  EXPECT_VP(upper_viewpoint_full, iso, none, send, none, send, none);
  EXPECT_VP(upper_viewpoint_full, iso, none, share, none, share, none);
  EXPECT_VP(upper_viewpoint_full, iso, none, alias, none, tag, none);
  EXPECT_VP(upper_viewpoint_full, iso, none, any, none, tag, none);

  EXPECT_VP(lower_viewpoint_full, iso, none, read, none, send, none);
  EXPECT_VP(lower_viewpoint_full, iso, none, send, none, send, none);
  EXPECT_VP(lower_viewpoint_full, iso, none, share, none, share, none);
  EXPECT_VP(lower_viewpoint_full, iso, none, alias, none, send, none);
  EXPECT_VP(lower_viewpoint_full, iso, none, any, none, send, none);

  // trn origin (non-eph) — send/share
  EXPECT_VP(upper_viewpoint_full, trn, none, send, none, send, none);
  EXPECT_VP(upper_viewpoint_full, trn, none, share, none, share, none);

  // val origin
  EXPECT_VP(upper_viewpoint_full, val, none, read, none, val, none);
  EXPECT_VP(upper_viewpoint_full, val, none, send, none, share, none);
  EXPECT_VP(lower_viewpoint_full, val, none, read, none, val, none);
  EXPECT_VP(lower_viewpoint_full, val, none, send, none, share, none);

  // box origin
  EXPECT_VP(upper_viewpoint_full, box, none, read, none, box, none);
  EXPECT_VP(upper_viewpoint_full, box, none, send, none, tag, none);
  EXPECT_VP(lower_viewpoint_full, box, none, read, none, val, none);
  EXPECT_VP(lower_viewpoint_full, box, none, send, none, share, none);

  // ref origin (identity)
  EXPECT_VP(upper_viewpoint_full, ref, none, read, none, read, none);
  EXPECT_VP(upper_viewpoint_full, ref, none, send, none, send, none);
  EXPECT_VP(lower_viewpoint_full, ref, none, read, none, read, none);
  EXPECT_VP(lower_viewpoint_full, ref, none, send, none, send, none);
}

TEST_F(CapTest, ViewpointRightEphemeral)
{
  // Through a non-ephemeral left side, an iso^ keeps its ^ under iso, trn and
  // ref, and a trn^ keeps it only under ref. A trn^ loses its ^ under trn
  // because box aliases of the object can exist, and the trn on the left can
  // later become a val.
  EXPECT_VP(upper_viewpoint_full, iso, none, iso, hat, iso, hat);
  EXPECT_VP(upper_viewpoint_full, trn, none, iso, hat, iso, hat);
  EXPECT_VP(upper_viewpoint_full, ref, none, iso, hat, iso, hat);
  EXPECT_VP(upper_viewpoint_full, trn, none, trn, hat, trn, none);
  EXPECT_VP(upper_viewpoint_full, ref, none, trn, hat, trn, hat);

  EXPECT_VP(upper_viewpoint_full, iso, none, trn, hat, iso, none);
  EXPECT_VP(upper_viewpoint_full, val, none, iso, hat, val, none);
  EXPECT_VP(upper_viewpoint_full, val, none, trn, hat, val, none);
  EXPECT_VP(upper_viewpoint_full, box, none, iso, hat, tag, none);
  EXPECT_VP(upper_viewpoint_full, box, none, trn, hat, box, none);

  EXPECT_VP(upper_viewpoint_full, iso, hat, iso, hat, iso, hat);
  EXPECT_VP(upper_viewpoint_full, iso, hat, trn, hat, iso, hat);
  EXPECT_VP(upper_viewpoint_full, trn, hat, iso, hat, iso, hat);
  EXPECT_VP(upper_viewpoint_full, trn, hat, trn, hat, trn, hat);

  EXPECT_VP(lower_viewpoint_full, iso, none, iso, hat, iso, hat);
  EXPECT_VP(lower_viewpoint_full, trn, none, iso, hat, iso, hat);
  EXPECT_VP(lower_viewpoint_full, ref, none, iso, hat, iso, hat);
  EXPECT_VP(lower_viewpoint_full, trn, none, trn, hat, trn, none);
  EXPECT_VP(lower_viewpoint_full, ref, none, trn, hat, trn, hat);

  EXPECT_VP(lower_viewpoint_full, iso, none, trn, hat, iso, none);
  EXPECT_VP(lower_viewpoint_full, val, none, iso, hat, val, none);
  EXPECT_VP(lower_viewpoint_full, val, none, trn, hat, val, none);
  EXPECT_VP(lower_viewpoint_full, box, none, iso, hat, tag, none);
  EXPECT_VP(lower_viewpoint_full, box, none, trn, hat, box, none);

  EXPECT_VP(lower_viewpoint_full, iso, hat, iso, hat, iso, hat);
  EXPECT_VP(lower_viewpoint_full, iso, hat, trn, hat, iso, hat);
  EXPECT_VP(lower_viewpoint_full, trn, hat, iso, hat, iso, hat);
  EXPECT_VP(lower_viewpoint_full, trn, hat, trn, hat, trn, hat);
}

// An `iso^` or `trn^` left side adapts each concrete right capability to one
// that is at most what a `val` left side gives, in both the upper and the
// lower view tables. viewpoint_upper and viewpoint_lower rely on this to use
// `val` in place of an `iso^` or `trn^` that may or may not downgrade.
TEST_F(CapTest, EphemeralIsolatedViewNotAboveVal)
{
  const token_id lefts[] = {TK_ISO, TK_TRN};
  const token_id rights[] = {TK_ISO, TK_TRN, TK_REF, TK_VAL, TK_BOX, TK_TAG,
    TK_CAP_READ, TK_CAP_SEND, TK_CAP_SHARE, TK_CAP_ALIAS, TK_CAP_ANY};
  const token_id r_ephs[] = {TK_NONE, TK_EPHEMERAL, TK_ALIASED};

  for(token_id left : lefts)
  {
    for(token_id right : rights)
    {
      cap_member_t members[CAP_MEMBERS_MAX];
      int n = cap_members(right, TK_NONE, members);

      for(int i = 0; i < n; i++)
      {
        for(token_id r_eph : r_ephs)
        {
          token_id l_cap = members[i].cap;
          token_id l_e = r_eph;
          token_id v_cap = members[i].cap;
          token_id v_e = r_eph;
          ASSERT_TRUE(cap_view_upper(left, TK_EPHEMERAL, &l_cap, &l_e));
          ASSERT_TRUE(cap_view_upper(TK_VAL, TK_NONE, &v_cap, &v_e));
          EXPECT_TRUE(is_cap_sub_cap_bound(l_cap, l_e, v_cap, v_e))
            << token_id_desc(left) << "^->" << token_id_desc(members[i].cap)
            << " upper";

          l_cap = members[i].cap;
          l_e = r_eph;
          v_cap = members[i].cap;
          v_e = r_eph;
          ASSERT_TRUE(cap_view_lower(left, TK_EPHEMERAL, &l_cap, &l_e));
          ASSERT_TRUE(cap_view_lower(TK_VAL, TK_NONE, &v_cap, &v_e));
          EXPECT_TRUE(is_cap_sub_cap_bound(l_cap, l_e, v_cap, v_e))
            << token_id_desc(left) << "^->" << token_id_desc(members[i].cap)
            << " lower";
        }
      }
    }
  }
}

TEST_F(CapTest, ViewTwice)
{
  const token_id views[] = {ref, val, box};
  const token_id caps[] = {iso, trn, ref, val, box, tag};
  const token_id ephs[] = {none, hat, TK_ALIASED};

  ASSERT_EQ(ref, cap_view_twice(ref, ref));
  ASSERT_EQ(val, cap_view_twice(box, val));
  ASSERT_EQ(none, cap_view_twice(val, box));

  for(token_id outer : views)
  {
    for(token_id inner : views)
    {
      token_id both = cap_view_twice(outer, inner);

      if(both == none)
        continue;

      for(token_id cap : caps)
      {
        for(token_id eph : ephs)
        {
          SCOPED_TRACE(testing::Message() << "outer " << outer << " inner "
            << inner << " cap " << cap << " eph " << eph);

          viewpoint_result u = upper_viewpoint_full(inner, none, cap, eph);
          viewpoint_result one_u = upper_viewpoint_full(both, none, cap, eph);
          ASSERT_TRUE(u.defined);
          u = upper_viewpoint_full(outer, none, u.cap, u.eph);
          EXPECT_EQ(one_u.cap, u.cap);
          EXPECT_EQ(one_u.eph, u.eph);

          viewpoint_result l = lower_viewpoint_full(inner, none, cap, eph);
          viewpoint_result one_l = lower_viewpoint_full(both, none, cap, eph);
          EXPECT_EQ(one_l.defined, l.defined);

          if(!l.defined)
            continue;

          l = lower_viewpoint_full(outer, none, l.cap, l.eph);
          EXPECT_EQ(one_l.defined, l.defined);
          EXPECT_EQ(one_l.cap, l.cap);
          EXPECT_EQ(one_l.eph, l.eph);
        }
      }
    }
  }
}
