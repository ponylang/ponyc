#ifndef REACH_TYPE_IDENTITY_H
#define REACH_TYPE_IDENTITY_H

#include <platform.h>
#include "reach.h"
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/** One type can be written in many ways: Box[(A | B)] and Box[(B | A)], or an
 * alias and its body. Reach types are made by name, so one type can have
 * several, each with its own descriptor, and `match` has to accept the
 * descriptor of any of them. A type_identities_t finds the reach types that are
 * one type. Reach links them through reach_type_t.next_same.
 *
 * Two reach types are the same if the type checker treats their types as
 * equivalent, unless:
 * - one has X iso! or X trn! in its type arguments or elements where the other
 *   has X tag or X box. Shared generic code traces those differently until
 *   #8005 is fixed.
 * - one has an element that is a union with a member that another member
 *   includes, such as (C ref | C box), where the other has C box. They're one
 *   type only if the other member is a trait, interface or intersection that
 *   the first matches with its exact capability: with class C is T,
 *   (C ref | T ref) and T ref are one type, and (C ref | T box) and T box
 *   aren't. The same goes for a tuple, for each of its elements:
 *   ((C ref, U8) | (T ref, U8)) and (T ref, U8) are one type, and
 *   ((C ref, U8) | (C box, U8)) and (C box, U8) aren't.
 * - they're traits, interfaces or intersections that are equivalent only by
 *   their methods, and a member or type argument of either is X iso! or X trn!.
 *
 * The type checker's answers aren't transitive. It can accept A as B and B as
 * C, and not A as C, because of a ^ or because the comparison of A and C stops
 * without an answer. All three are one type here if the program uses all three.
 * If it uses only A and C, and their comparison has no answer, reach_finish
 * reports an error, except for tuples.
 */
type_identities_t* type_identities_new();

void type_identities_free(type_identities_t* ids);

/** Adds `type`, the type of a class, actor, primitive, struct or tuple that has
 * t as its reach type. Returns false if it was already added.
 */
bool type_identities_add(type_identities_t* ids, reach_type_t* t, ast_t* type,
  pass_opt_t* opt);

/** `type` has t as its reach type. Returns a reach type that is the same type
 * and isn't linked with t yet, or NULL if there's none.
 */
reach_type_t* type_identities_find(type_identities_t* ids, reach_type_t* t,
  ast_t* type, pass_opt_t* opt);

/** Calls `fn` for each two reach types that type_identities_find has compared
 * without an answer, and that aren't linked through other types. Tuples aren't
 * among them. It can call `fn` more than once for two types.
 */
void type_identities_undecided(type_identities_t* ids,
  void (*fn)(reach_type_t* a, reach_type_t* b, void* arg), void* arg);

/** a and b are nominal types with one definition, or two tuples. Returns
 * whether the type checker treats their type arguments, or their elements, as
 * equivalent.
 */
bool equivalent_elements(ast_t* a, ast_t* b, pass_opt_t* opt);

/** `type` is a nominal type with the definition of the nominal type t->ast.
 * Returns whether equivalent_elements is true for `type` and one of the types
 * that have t as their reach type.
 */
bool type_identities_equivalent(type_identities_t* ids, reach_type_t* t,
  ast_t* type, pass_opt_t* opt);

/** *a_type and *b_type are nominal types with one definition, and a and b are
 * their reach types, or NULL for one that has no reach type. Returns false if
 * the type arguments of each type that has a as its reach type, or of *a_type
 * if a is NULL, are known to differ from those of each one that has b, or of
 * *b_type if b is NULL. The recursion-divergence guard can stop a comparison,
 * and then it isn't known.
 *
 * When this returns true, it sets *a_type and *b_type to the first two such
 * types that may be equivalent.
 */
bool type_identities_may_be_equivalent(type_identities_t* ids, reach_type_t* a,
  reach_type_t* b, ast_t** a_type, ast_t** b_type, pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
