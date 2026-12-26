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
 * could_overlap ignores the capabilities of the two types themselves. It
 * compares most parts of them itself, and of two type arguments also the
 * capabilities. For that, it takes what each of the two can have:
 *
 * - A type parameter, a view through one, and what it compares with a type
 *   parameter's binding can have any capability.
 * - A view through `this` can have those that a ref, val or box `this` gives.
 * - An iso or a val can be a tag, and a trn a box, and the other way around,
 *   because the two types can share a descriptor until ponylang/ponyc#8005 is
 *   done.
 *
 * It compares the capabilities of the members of a union or an intersection in
 * a type argument only if the type argument holds no type parameter, and if it
 * didn't reach the type argument through a type parameter's binding or
 * constraint.
 * It gives a part to the subtype check instead when all of these
 * hold:
 *
 * - The part holds no type parameter and no arrow.
 * - The rules that compare no types don't decide it.
 * - could_overlap didn't reach the part through a type parameter's binding
 *   or constraint, or through the methods of an intersection whose members
 *   it found by following a binding.
 *
 * The subtype check ignores the part's own capability, but compares the
 * capabilities inside its type arguments. Types that differ only in the `^`
 * of an iso or trn type argument count as one type until #8005 is fixed, so
 * could_overlap gives OVERLAP_NO only when no form of one type overlaps any
 * form of the other (see typeforms.h).
 *
 * Only OVERLAP_NO is a proof: no instantiation lets one value have both
 * types. OVERLAP_MAYBE means the check found no proof. OVERLAP_INDETERMINATE
 * means the check stopped before it found one. It stops at the guard on
 * expansive cycles, at the subtype check's guard on a pair that it was
 * given, at a pair whose forms can't all be listed, at the depth limit on
 * nested calls, at a work limit that a test sets, and at the work budget,
 * which is a fixed number of counted operations. It also stops when it can't
 * key a definition, because two definitions have the same key or an anonymous
 * definition's method is no longer in its type. A correct compiler gives
 * neither of these two. The budget counts the check's own work and a fixed
 * number of operations for each part it gives to the subtype check, not the
 * work of the subtype check. It doesn't count the queries that ignore all
 * capabilities, which have a limit of their own. When the check must compare
 * the two types in each of their forms, each form has the whole budget.
 *
 * An `iftype` or a guard narrows a type parameter. If one of the two types
 * names the narrowed type parameter, its constraint holds for the type
 * parameter wherever it is in the two types.
 *
 * Neither the order of the arguments nor the order of the declarations, of a
 * type's methods, or of the members of a union, an intersection or a
 * provides list changes the result or the work, with these exceptions:
 *
 * - Two or more lambda types in one union, intersection or provides list, or
 *   inside its members, take their order in the check from the order they
 *   are written in, and so do the lambda types of FFI declarations of one
 *   name. When they are reordered, the work can change.
 * - The compiler can build different definitions for some type parameter
 *   constraints that hold two lambda types, depending on their order
 *   (ponylang/ponyc#8111).
 * - The check orders two packages whose directories have the same name,
 *   ignoring the case of ASCII letters, by the order in which they were
 *   loaded.
 * - The check meets the `iftype` specializations of a method in the order
 *   in which they are written, which the language gives a meaning. When
 *   they are reordered, the work can change.
 * - A union in the program keeps the first of two tuples that are subtypes
 *   of each other, such as `(I1, U8)` and `(I2, U8)` for two interfaces with
 *   the same methods. A union that the compiler builds does so only if no
 *   tuple joins them. So the order can change the type that the check
 *   receives, and with it the work and the result.
 *
 * The check also orders what it compares by the names of definitions, of
 * methods and of package directories, and by the positions of type
 * parameters, so renaming a definition, a method or a package's directory,
 * or reordering a list of type parameters, can change the work. A package's
 * directory name is the last part of the path that the compiler found for
 * the package. The check ignores the case of ASCII letters in it, but not of
 * other letters, and on Windows a symbolic link, a junction or a short name
 * can give one directory another name. The directory of the program's own
 * package, the one the compiler was given, doesn't count: that package has
 * a fixed place in the order, but only where it is the program, so a query on
 * the types of a package that is the program in one compile and a dependency
 * in another can do different work in the two. Where the work changes, a
 * call can stop at a different point. ponylang/ponyc#8131 tracks replacing
 * the limits that such a stop depends on.
 *
 * A call that neither guard, the depth limit, a work limit nor the budget
 * stops gives the same result in every such order and naming, with two
 * exceptions. First, when the types force a type parameter into an
 * equation in which it occurs in its own binding or link, through a type
 * argument, a union or an intersection, such as `A = Wrap[B]` and
 * `B = Box[A]`, or `A = (B | U8)` and `A = B`, the check refuses the binding
 * or link that it meets second. Which one that is follows names, so renaming
 * a method can change NO into MAYBE (ponylang/ponyc#8142). Both results are
 * sound. Second, where the compiler builds different definitions or a
 * different type, as the exceptions above for ponylang/ponyc#8111 and for
 * tuples in a union say, the check compares what it receives, and the result
 * can follow it. Both results are sound for the types the check receives.
 *
 * Only OVERLAP_NO may let a caller skip a check or report that a match can
 * never happen. A caller that reports an error without a proof tells
 * OVERLAP_INDETERMINATE from OVERLAP_MAYBE, so that the error can say that
 * the check stopped before it decided.
 *
 * A call can't run inside another call on the same thread.
 */
overlap_t could_overlap(ast_t* a, ast_t* b, pass_opt_t* opt);

/**
 * Whether some form of `sub` is a subtype of some form of `super`, ignoring
 * their own capabilities (see is_subtype_ignore_cap_any_form, also for types
 * whose forms can't all be listed).
 * OVERLAP_MAYBE means that one is, OVERLAP_NO that none is, and
 * OVERLAP_INDETERMINATE that a check stopped before it decided, or that a type
 * holds a type parameter or an arrow. For those, use
 * is_subtype_ignore_cap_any_form, whose true result is certain. This function
 * can also decide a pair whose forms can't all be listed. It counts as a
 * could_overlap call for the limits and the counts below.
 *
 * TODO(#8005): remove this with the forms (see type_forms_t).
 */
overlap_t overlap_any_form_sub(ast_t* sub, ast_t* super, pass_opt_t* opt);

/**
 * Whether `sub` can be a subtype of `super` when all capabilities of types are
 * ignored, also those inside type arguments. The capability that a method
 * needs for its receiver counts, because it belongs to the definition.
 * OVERLAP_NO means that it can't be with any capabilities. The other results
 * prove nothing. It has a lower limit than could_overlap, and gives
 * OVERLAP_INDETERMINATE when it stops there.
 *
 * TODO(#8086): remove this with takes_fallback in gentrace.c.
 */
overlap_t overlap_any_cap_sub(ast_t* sub, ast_t* super, pass_opt_t* opt);

/**
 * Whether `sub` isn't a subtype of `super` under any instantiation of their
 * type parameters, ignoring the capabilities of the two types themselves.
 * Types that differ in the `^` of a type argument count as different types, as
 * they do in the type system, if the type argument holds no type parameter.
 * True is a proof. False isn't: the check may have found none, or stopped. It
 * counts as a could_overlap call for the limits and the counts below.
 *
 * TODO(#8005): remove this with the forms (see type_forms_t).
 */
bool never_subtype_as_written(ast_t* sub, ast_t* super, pass_opt_t* opt);

/**
 * The name by which could_overlap orders the package `module`: the name of
 * the package's directory, which is module_filename, with ASCII letters in
 * lower case, or an empty name for the program's own package, the one the
 * compiler was given, which could_overlap puts before every other package.
 * could_overlap orders two other packages with one name by
 * module_load_index. For tests.
 */
const char* overlap_package_key(ast_t* module, pass_opt_t* opt);

/**
 * The order in which could_overlap sorts the members of unions and
 * intersections: negative when `a` comes before `b`, 0 when they are the same
 * type, and positive when `a` comes after `b`. Each type is first put in
 * canonical form, as could_overlap puts the types it compares. For tests.
 */
int overlap_cmp_type(ast_t* a, ast_t* b, pass_opt_t* opt);

/**
 * The number of relation steps and other steps of fixed cost that the last
 * could_overlap call on this thread counted. For tests of how the work of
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
 * thread counted. For tests of how the work of could_overlap grows.
 */
size_t overlap_occurs_visit_count(void);

/**
 * The number of steps in progress that the last could_overlap call on this
 * thread counted when it examined them to find a repeated step or to stop a
 * growing chain of steps, or when a remembered result added them to what a step
 * depends on. For tests of how the work of could_overlap grows.
 */
size_t overlap_scan_count(void);

/**
 * The number of type nodes that the last could_overlap call on this thread
 * counted when it made, copied, compared, sorted or visited them. For tests of
 * how the work of could_overlap grows.
 */
size_t overlap_node_count(void);

/**
 * Stop each later could_overlap call on this thread once the sum of the five
 * counts above passes `limit`, returning OVERLAP_INDETERMINATE. A call that
 * compares the types in each of their forms can count `limit` operations more
 * for each form. The limit counts operations, not time. The work budget still
 * applies, so a limit above it has no effect. 0 removes the limit and leaves
 * the budget. For tests.
 */
void overlap_set_work_limit(size_t limit);

/**
 * Whether the last could_overlap call on this thread stopped because it
 * reached the work limit, the work budget or the depth limit, or because it
 * couldn't key a definition: two definitions had the same key, or an
 * anonymous definition's method was no longer in its type. A correct
 * compiler gives neither. For tests.
 */
bool overlap_limit_hit(void);

/**
 * The number of type nodes in t, counting nominal types and alias references
 * with their type arguments only.
 */
size_t type_size(ast_t* t);

PONY_EXTERN_C_END

#endif
