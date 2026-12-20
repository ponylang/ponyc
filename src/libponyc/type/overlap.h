#ifndef TYPE_OVERLAP_H
#define TYPE_OVERLAP_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/**
 * The result of could_overlap. OVERLAP_NO is 0, so `if(could_overlap(...))`
 * treats both of the others as overlap.
 */
typedef enum
{
  OVERLAP_NO = 0,
  OVERLAP_MAYBE,
  OVERLAP_INDETERMINATE
} overlap_t;

/**
 * Whether one runtime value can have both types `a` and `b` under some valid
 * instantiation of their type parameters. The definitions that the types name
 * must have passed PASS_TRAITS, which adds the methods that a definition
 * inherits.
 *
 * Each part of the two types that holds no type parameter, no arrow and no
 * alias whose body holds `^` goes whole to the subtype check, which ignores
 * the part's own capability but compares the capabilities inside its type
 * arguments. could_overlap ignores the capabilities of all other parts,
 * including a type argument at an invariant position.
 *
 * Only OVERLAP_NO is a proof: no instantiation lets one value have both
 * types. OVERLAP_MAYBE means the check found no proof. OVERLAP_INDETERMINATE
 * means the check stopped before it found one: at a recursion guard, at the
 * depth limit on nested calls, at a work limit that a test sets, or at the
 * work budget, a fixed number of counted operations. The budget counts the
 * check's own work and the work that the subtype checks it calls report.
 *
 * The result can change when the arguments change places, or when a type's
 * methods are in a different order. A call that stops at a limit can give
 * INDETERMINATE in one order and another result in the other. Also, the order
 * decides which binding a type parameter gets first. When that binding holds
 * no type parameter, the later parts that meet it go whole to the subtype
 * check, which compares the capabilities inside their type arguments, so one
 * order can give NO where the other gives MAYBE. In every order, a NO is a
 * proof. Callers that skip a check or report "can never match" must test for
 * OVERLAP_NO and treat the other two results the same way.
 *
 * A call can't run inside another call on the same thread.
 */
overlap_t could_overlap(ast_t* a, ast_t* b, pass_opt_t* opt);

/**
 * The number of relation steps the last could_overlap call on this thread
 * took, with the other steps of fixed cost: methods examined by shape and
 * types visited while flattening intersections. For tests of how the work of
 * could_overlap grows.
 */
size_t overlap_step_count(void);

/**
 * The number of saved versions that the last could_overlap call on this
 * thread checked to decide whether a remembered result still holds, or
 * copied to remember a result. For tests of how the work of could_overlap
 * grows.
 */
size_t overlap_validation_count(void);

/**
 * The number of occurs-check visits the last could_overlap call on this
 * thread made, with an alias reference counted as one more than its size.
 * For tests of how the work of could_overlap grows.
 */
size_t overlap_occurs_visit_count(void);

/**
 * The number of steps in progress that the last could_overlap call on this
 * thread examined to find a repeated step or to stop a growing chain of
 * steps, or that a remembered result added to what a step depends on. A step
 * that the check compares in full counts once for each node of its pair. For
 * tests of how the work of could_overlap grows.
 */
size_t overlap_scan_count(void);

/**
 * The number of type nodes the last could_overlap call on this thread copied,
 * compared or visited: the nodes of the trees it made, the size of each pair
 * that its relation steps hashed and compared, and the nodes it visited, with
 * an alias reference counted as one more than its size, to find whether
 * subtype.c can decide a type alone. It also counts the work that the subtype
 * check reported for each pair that holds no type parameter (see
 * subtype_work_count). For tests of how the work of could_overlap grows.
 */
size_t overlap_node_count(void);

/**
 * Stop each later could_overlap call on this thread once the sum of the five
 * counts above passes `limit`, returning OVERLAP_INDETERMINATE. The limit
 * counts operations, not time. The work budget still applies, so a limit
 * above it has no effect. 0 removes the limit and leaves the budget. For
 * tests.
 */
void overlap_set_work_limit(size_t limit);

/**
 * Whether the last could_overlap call on this thread stopped because it
 * reached the work limit, the work budget or the depth limit. For tests.
 */
bool overlap_limit_hit(void);

PONY_EXTERN_C_END

#endif
