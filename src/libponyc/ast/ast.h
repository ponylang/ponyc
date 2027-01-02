#ifndef AST_H
#define AST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include "error.h"
#include "printbuf.h"
#include "token.h"
#include "symtab.h"
#include "source.h"
#include "stringtab.h"

#include <platform.h>

PONY_EXTERN_C_BEGIN

typedef struct ast_t ast_t;

typedef enum
{
  AST_OK,
  AST_IGNORE,
  AST_ERROR,
  AST_FATAL
} ast_result_t;

enum
{
  AST_FLAG_PASS_MASK    = 0x1F,
  AST_FLAG_CAN_ERROR    = 0x40,
  AST_FLAG_CAN_SEND     = 0x80,
  AST_FLAG_MIGHT_SEND   = 0x100,
  AST_FLAG_IN_PARENS    = 0x200,
  AST_FLAG_AMBIGUOUS    = 0x400,
  AST_FLAG_BAD_SEMI     = 0x800,
  AST_FLAG_MISSING_SEMI = 0x1000,
  AST_FLAG_PRESERVE     = 0x2000, // Do not process
  AST_FLAG_RECURSE_1    = 0x4000,
  AST_FLAG_DONE_1       = 0x8000,
  // On a TK_TYPE only. The recursion check of type aliases accepts the alias
  // and each alias it refers to.
  AST_FLAG_RECURSION_CHECKED = AST_FLAG_DONE_1,
  AST_FLAG_ERROR_1      = 0x10000,
  AST_FLAG_RECURSE_2    = 0x20000,
  AST_FLAG_DONE_2       = 0x40000,
  // On a TK_TYPE only. The names in the alias's body mean the same types in a
  // copy of the body.
  AST_FLAG_BODY_BOUND = AST_FLAG_DONE_2,
  AST_FLAG_ERROR_2      = 0x80000,
  // On expressions/statements: jumps away (control flow) without a value.
  // On a TK_ISECTTYPE or TK_TYPEALIASREF, the bit is AST_FLAG_ISECT_CHECKED.
  AST_FLAG_JUMPS_AWAY   = 0x100000,
  // On a TK_ISECTTYPE or TK_TYPEALIASREF only (disjoint from expressions and
  // statements): an error-reporting pre-reduction check already covers this
  // intersection or alias reference. Such a check runs for a viewed arrow, an
  // unmodified default type argument, or an already-checked sibling nominal
  // type argument, and covers all intersection rules including capability
  // checks after viewpoint adaptation. Error-reporting intersection checks
  // skip it to avoid duplicate errors; error-free validity queries still check
  // it. `ast_dup` preserves the flag. Reification clears it on template nodes
  // except when reifying for an intersection precheck or a default whose
  // prechecks will be committed.
  AST_FLAG_ISECT_CHECKED = AST_FLAG_JUMPS_AWAY,
  // On a type: some field may be unset.
  // On a TK_THIS, the bit is AST_FLAG_ASSUMED_COMPLETE.
  // On a TK_IFTYPE_SET, the bit is AST_FLAG_IFTYPE_TAKEN_BRANCH.
  // On a TK_TYPEARGS, the bit is AST_FLAG_TYPEARGS_UNDECIDED.
  AST_FLAG_INCOMPLETE   = 0x200000,
  // On a TK_THIS only (disjoint from types): the expr pass typed it as if every
  // field had a value, before the code that runs earlier had types. The flow
  // pass checks that every field has one.
  AST_FLAG_ASSUMED_COMPLETE = AST_FLAG_INCOMPLETE,
  // On a TK_IFTYPE_SET only (disjoint from types and TK_THIS): an iftype (or
  // a nested iftype in a non-jumping branch of one) passed as a direct call
  // argument to a parameter whose type is an intersection that isn't valid or
  // can't be consumed, checked against each member without retyping. Or an
  // iftype that is destructured with a `_` for an element, which can be without
  // a type outside of its branch. Reach and codegen use the taken branch's type
  // and value instead of the iftype's overall type.
  AST_FLAG_IFTYPE_TAKEN_BRANCH = AST_FLAG_INCOMPLETE,
  // On a TK_TYPEARGS only (disjoint from types, TK_THIS and TK_IFTYPE_SET): the
  // type arguments that a call writes for a method, if ponyc can't tell whether
  // a member of the receiver accepts them. The arguments of the call can still
  // show that the member doesn't count. settle_members in expr/call.c checks
  // that and clears the flag.
  AST_FLAG_TYPEARGS_UNDECIDED = AST_FLAG_INCOMPLETE,
  // On TK_USE: import the referenced module.
  // On child 0 of a TK_METHODGROUP, the bit is AST_FLAG_OVERRIDDEN_DEFAULT.
  // On TK_VAR and TK_LET, the bit is AST_FLAG_INFERRED_TYPE.
  // On TK_VARREF, TK_LETREF and TK_PARAMREF, the bit is AST_FLAG_AUTO_CONSUMED.
  // On a type, the bit is AST_FLAG_WRITTEN_AS_UNION.
  // On a TK_SEQ, the bit is AST_FLAG_TYPE_FIELD_INIT.
  // On a TK_THISTYPE, the bit is AST_FLAG_ENCLOSING_THIS.
  // On a TK_TYPE, the bit is AST_FLAG_RELATED_MEMBERS.
  // On the capability of a TK_TYPEPARAMREF, the bit is AST_FLAG_WRITTEN_CAP.
  // On a TK_IFTYPE_SET, the bit is AST_FLAG_IFTYPE_DECLARED_TARGET.
  // On a TK_PARAM, the bit is AST_FLAG_TYPES_DIFFER.
  // On TK_WHILE and TK_REPEAT, the bit is AST_FLAG_BREAK_ERROR.
  // On the definition of a literal's anonymous type, the bit is
  // AST_FLAG_LITERAL_NEVER_RUNS.
  AST_FLAG_IMPORT       = 0x400000,
  // On child 0 of a TK_METHODGROUP only (disjoint from TK_USE): an unguarded
  // default retained only for its static signature because an inherited
  // trailing IFTYPE_TRUE specialization could not replace it. PASS_TRAITS
  // keeps AST_FLAG_PROVIDED_BODY on child 0 so narrower subtypes can restore
  // child 0's default body, and body attachment omits child 0's body.
  AST_FLAG_OVERRIDDEN_DEFAULT = AST_FLAG_IMPORT,
  // On TK_VAR and TK_LET only (disjoint from TK_USE and TK_METHODGROUP
  // children): the source gives no type for the local, and the type child
  // holds the type that the expr pass inferred. Matched by its value in
  // `UnwrittenType` in `tools/pony-lsp/skip_unwritten_types.pony` and in
  // `AST._is_inferred_local_type` in
  // `tools/lib/ponylang/pony_compiler/pony_compiler/ast.pony`.
  AST_FLAG_INFERRED_TYPE = AST_FLAG_IMPORT,
  // On TK_VARREF, TK_LETREF and TK_PARAMREF only (disjoint from TK_USE,
  // TK_METHODGROUP children, TK_VAR and TK_LET): a read of the local at this
  // reference consumes it.
  AST_FLAG_AUTO_CONSUMED = AST_FLAG_IMPORT,
  // On a type only (disjoint from the nodes above): the one member left of a
  // union whose other members were redundant, or the tuple that its members
  // were joined into. It says how that place in the source is written. A copy of
  // the type can be used for something else, so read it only in a type
  // parameter's written constraint, in type alias bodies and in the type
  // arguments of an alias or a lambda type, as is_constructable,
  // is_constructable_constraint and receiver_written_union do. On a tuple,
  // is_bindable also reads it in the type of a parameter. A copy is for the same
  // parameter there, with other type arguments for its class or trait.
  AST_FLAG_WRITTEN_AS_UNION = AST_FLAG_IMPORT,
  // The sequence around a field initialiser of a class, actor or struct that
  // the sugar pass copied into a constructor. The initialiser isn't nested in
  // the constructor. A lookup that starts in it skips what the constructor
  // declares (ast_get), and its locals are checked against the type's names.
  // The scope pass makes the sequence a scope when the initialiser declares a
  // local outside any nested scope.
  AST_FLAG_TYPE_FIELD_INIT = AST_FLAG_IMPORT,
  // On a TK_THISTYPE in the text of a literal that the expr pass hasn't turned
  // into a type yet: the `this` of the method around the literal, and not of
  // the literal's own method. See bind_enclosing_this in expr/lambda.c. It
  // can't be a bit that ast_setflag_tree sets, because that can reach a `this`
  // of the literal's own.
  AST_FLAG_ENCLOSING_THIS = AST_FLAG_IMPORT,
  // On a TK_TYPE only (disjoint from the nodes above). The alias has no type
  // parameters. What a reference to it without a capability, a `!` or a `^`
  // unfolds to has a union with two members that are the same type, two
  // equivalent tuples, or a member that is a strict subtype of another one.
  AST_FLAG_RELATED_MEMBERS = AST_FLAG_IMPORT,

  // Set on the capability child of a TK_TYPEPARAMREF when an explicit
  // capability was written, distinguishing written capabilities from
  // constraint-derived ones.
  AST_FLAG_WRITTEN_CAP = AST_FLAG_IMPORT,
  // On TK_IFTYPE_SET only (disjoint from the nodes above): the iftype's own
  // type wasn't valid, but its branches fit its declared target, or each of the
  // types that the members of a union take. Also set together with
  // AST_FLAG_IFTYPE_WAITS, before the branches are checked. Set through
  // iftype_mark_declared_target.
  AST_FLAG_IFTYPE_DECLARED_TARGET = AST_FLAG_IMPORT,

  // The signature is joined from methods of members of a union that take
  // different types for this parameter. The union can be a member of an
  // intersection (see methods_that_differ).
  AST_FLAG_TYPES_DIFFER = AST_FLAG_IMPORT,
  // A break of this loop has an error, so its value isn't in the loop's type.
  AST_FLAG_BREAK_ERROR = AST_FLAG_IMPORT,
  // On the definition of the anonymous type of an object literal or a lambda
  // only (disjoint from type expressions): no types satisfy the guard and the
  // iftypes around the literal, so nothing creates it.
  AST_FLAG_LITERAL_NEVER_RUNS = AST_FLAG_IMPORT,

  // Loop part has a reachable break without a value.
  // On a type argument, the bit is AST_FLAG_DEFAULT_TYPEARG.
  // On a TK_TYPEPARAM, the bit is AST_FLAG_ALIAS_TYPEPARAM.
  AST_FLAG_MAY_BREAK    = 0x800000,
  // On the type arguments of a TK_TYPEALIASREF and the types in a method
  // reference's TK_TYPEARGS only (disjoint from loop parts): the program
  // doesn't write this type argument, and the type is the type parameter's
  // default. A copy of the type keeps the flag, so read it only there.
  AST_FLAG_DEFAULT_TYPEARG = AST_FLAG_MAY_BREAK,
  // On a TK_TYPEPARAM of a lambda interface generated inside a type alias body
  // (disjoint from loop parts and type arguments): marks an outer alias type
  // parameter collected into the lambda interface, allowing capability-set
  // constraints on that parameter in the lambda's generic method constraints
  // until substituted at a use site.
  AST_FLAG_ALIAS_TYPEPARAM = AST_FLAG_MAY_BREAK,
  // On TK_ARROW only: the compiler made this arrow's left side, or the arrow is
  // a copy of a written one that the flatten pass checks. The flatten pass
  // doesn't apply the rules for a written left side to it. Set it only through
  // ast_arrow_mark_provenance, which says when that is allowed, and call that
  // after replacing an arrow's left side. ast_dup and ast_from_arrow copy it.
  // On a TK_IFTYPE_SET, the bit is AST_FLAG_FFI_BRANCHES.
  // On a TK_TYPEALIASREF, it's AST_FLAG_DEFERRED_MODIFIER.
  // On a TK_PROVIDES, it's AST_FLAG_PROVIDES_REPORTED.
  // On a type's ephemerality child, the bit is AST_FLAG_WRITTEN_EPHEMERAL.
  // On the capability of a TK_TYPEPARAMREF, it's AST_FLAG_CAP_INSTANCE.
  // On a TK_FUN or a TK_LAMBDA, it's AST_FLAG_WRITES_THIS_VIEW.
  AST_FLAG_ARROW_BUILT = 0x1000000,
  // On a TK_FUN or a TK_LAMBDA only: a type in its text has `this->` for its
  // own `this`, which only a box function can have. It can't be
  // AST_FLAG_IMPORT: on a function, that's AST_FLAG_OVERRIDDEN_DEFAULT.
  AST_FLAG_WRITES_THIS_VIEW = AST_FLAG_ARROW_BUILT,
  // On a TK_TYPEALIASREF only: the program didn't write the `!` or `^` after
  // it. The names pass put it there (typealias_defer_modifier).
  AST_FLAG_DEFERRED_MODIFIER = AST_FLAG_ARROW_BUILT,
  // On a TK_PROVIDES only: an error in a type in this list is reported. If an
  // alias stands for that type, its type arguments can have the same mistake.
  AST_FLAG_PROVIDES_REPORTED = AST_FLAG_ARROW_BUILT,
  // On TK_IFTYPE_SET only (disjoint from types): an argument of an FFI call
  // whose branches each fit the parameter, although the type of the branches
  // together doesn't, or isn't valid. Also each iftype at the end of a branch
  // of one, even if its own type fits. The node has the parameter's type, so
  // only the branch's own type shows a tuple.
  AST_FLAG_FFI_BRANCHES = AST_FLAG_ARROW_BUILT,
  // On a type's ephemerality child only (disjoint from TK_ARROW,
  // TK_TYPEALIASREF, and TK_IFTYPE_SET): the program wrote a `^` here. The
  // names pass drops a `^` that has no effect, as in `val^`, but it's still an
  // error in a constraint. A later pass can copy or change the type without
  // updating this, so read it only in the check of written types
  // (written_type.c).
  AST_FLAG_WRITTEN_EPHEMERAL = AST_FLAG_ARROW_BUILT,
  // On the capability child of a TK_TYPEPARAMREF only (disjoint from the nodes
  // above): the type parameter stands for an iso^ or a trn^. See
  // type_is_instance.
  AST_FLAG_CAP_INSTANCE = AST_FLAG_ARROW_BUILT,
  // On an argument's TK_SEQ only, a default argument copied into a call: every
  // method that the call can run is the one that the default was copied from,
  // with the type arguments that the copy has.
  // On a TK_ISECTTYPE, the bit is AST_FLAG_MODIFIED_SUBJECT.
  // On a TK_IFTYPE_SET, the bit is AST_FLAG_IFTYPE_WAITS.
  // On a TK_TYPE, the bit is AST_FLAG_NO_TUPLE.
  // On a TK_UNIONTYPE or a TK_TUPLETYPE, the bit is AST_FLAG_UNDECIDED_UNION.
  // On a TK_TYPEARGS or the typeargs TK_NONE child of TK_NOMINAL /
  // TK_TYPEALIASREF, the bit is AST_FLAG_DEFAULT_DEFERRED.
  // On a TK_FUN, TK_BE, or TK_NEW, the bit is AST_FLAG_PROVIDED_BODY.
  AST_FLAG_ONLY_DEFAULT = 0x2000000,
  // On a TK_FUN, TK_BE, or TK_NEW only (disjoint from the nodes above): the
  // method is a trait/interface template or an unchecked provided method whose
  // body exists on its donor even though child 7 is TK_NONE. Cleared when
  // attach_provided_bodies attaches or omits the checked body.
  AST_FLAG_PROVIDED_BODY = AST_FLAG_ONLY_DEFAULT,
  // On a TK_TYPEARGS or the typeargs TK_NONE child of TK_NOMINAL or
  // TK_TYPEALIASREF: one or more trailing default type arguments were deferred
  // during PASS_NAME_RESOLUTION. While set, the node holds only the resolved
  // leading arguments (staying TK_NONE when none were resolved). Resolved to
  // full arity and cleared before PASS_FLATTEN checks the node.
  AST_FLAG_DEFAULT_DEFERRED = AST_FLAG_ONLY_DEFAULT,
  // On a TK_ISECTTYPE in a narrowed type parameter's constraint only (disjoint
  // from arguments): the subject of the iftype or of a clause of the method
  // guard has a `!` or a `^`, or is a type argument with a converted
  // capability. It's on the constraint, which has two children, and on each
  // TK_ISECTTYPE around a copy of a right side in it, which has one.
  // typeparam_finish_narrowing replaces both. See typeparam_subject_right. A
  // type argument can be in a constraint, so this can't be a bit that a type
  // argument has.
  AST_FLAG_MODIFIED_SUBJECT = AST_FLAG_ONLY_DEFAULT,
  // On a TK_IFTYPE_SET only (disjoint from arguments' TK_SEQs and types): an
  // argument, or an iftype at the end of a branch of one, whose own type isn't
  // valid, for a parameter whose type names a type parameter that the call had
  // no type argument for. The type is no evidence for that type argument
  // (iftype_waits_for_typearg).
  AST_FLAG_IFTYPE_WAITS = AST_FLAG_ONLY_DEFAULT,
  // On a TK_TYPE only (disjoint from the nodes above). The alias can only stand
  // for a type with a tuple in it if one of its type arguments has one. The
  // type arguments of a class don't count.
  AST_FLAG_NO_TUPLE = AST_FLAG_ONLY_DEFAULT,
  // On a TK_UNIONTYPE or a TK_TUPLETYPE only (disjoint from the nodes above).
  // type_union_gather or type_union_complete made the type, and the compiler
  // can't tell which of its members are redundant.
  AST_FLAG_UNDECIDED_UNION = AST_FLAG_ONLY_DEFAULT,
  // Loop part has a reachable value break.
  // On a specialization in a TK_METHODGROUP, the bit is AST_FLAG_NEVER_HOLDS.
  // On a TK_ISECTTYPE, it's AST_FLAG_ALIASED_SUBJECT in a constraint, and
  // AST_FLAG_WRITTEN_ISECT elsewhere.
  // On a TK_TYPEPARAM, it's AST_FLAG_DEPENDENT_NARROWING.
  // On a TK_ARROW, it's AST_FLAG_RECORDED_STEPS.
  // On a TK_UNIONTYPE, it's AST_FLAG_EACH_CAP.
  // On a TK_TYPE, it's AST_FLAG_NEVER_RELATED.
  AST_FLAG_MAY_BREAK_VALUE = 0x4000000,
  // On a TK_TYPE only. In a union in what the alias stands for, no member is a
  // subtype of another one, whatever type arguments, capability, `!` or `^` a
  // reference to the alias has.
  AST_FLAG_NEVER_RELATED = AST_FLAG_MAY_BREAK_VALUE,
  // On a TK_ISECTTYPE with AST_FLAG_MODIFIED_SUBJECT around the copy of a right
  // side: it records a `!` on the subject. Without this flag, it records a `^`.
  AST_FLAG_ALIASED_SUBJECT = AST_FLAG_MAY_BREAK_VALUE,
  // On the TK_ISECTTYPE of a value only (disjoint from the one above): the
  // program writes it there, and it doesn't come from an alias. The flatten
  // pass sets this, and a viewpoint keeps it. After a viewpoint, only the
  // capabilities of one with this flag can be merged.
  AST_FLAG_WRITTEN_ISECT = AST_FLAG_MAY_BREAK_VALUE,
  // On an inherited specialization in a TK_METHODGROUP only (disjoint from loop
  // parts): no type arguments that meet the constraints satisfy its guard, but
  // only guard_never_holds finds that. It stays, because without it the type
  // could be a subtype of fewer types. It can lack a body. The reach pass can
  // select it for type arguments that don't meet the constraints.
  AST_FLAG_NEVER_HOLDS = AST_FLAG_MAY_BREAK_VALUE,
  // On a narrowed type parameter only: the condition or guard doesn't name it.
  // See typeparam_is_dependent_narrowing.
  AST_FLAG_DEPENDENT_NARROWING = AST_FLAG_MAY_BREAK_VALUE,
  // On a TK_ARROW only: the program didn't write this viewpoint. The compiler
  // made it, as `ref->T`, to record steps on T. See viewpoint_recorded_type.
  AST_FLAG_RECORDED_STEPS = AST_FLAG_MAY_BREAK_VALUE,
  // On a TK_UNIONTYPE in the supertype of a dependent narrowing only: it stands
  // for one type with a set of capabilities that has no name, with a member for
  // each capability. See undo_change in typeparam.c.
  AST_FLAG_EACH_CAP = AST_FLAG_MAY_BREAK_VALUE,
  // Loop part has a reachable continue.
  // On what a local reference refers to, and on a method, the bit is
  // AST_FLAG_CONSUMED. On a type or a TK_TYPEARGS, it's AST_FLAG_BUILT_TYPE.
  AST_FLAG_MAY_CONTINUE = 0x8000000,
  // On what a local reference refers to (TK_VAR, TK_LET, TK_PARAM,
  // TK_MATCH_CAPTURE, TK_LAMBDACAPTURE, or a field of an object literal; all
  // disjoint from loop parts): something consumes it or a field of it. On a
  // method: something in it consumes `this` or a field of `this`.
  AST_FLAG_CONSUMED = AST_FLAG_MAY_CONTINUE,
  // On a type or a TK_TYPEARGS only (disjoint from loop parts, methods and what
  // a local reference refers to): the program didn't write it here. The
  // compiler put it here, as a copy of a type from another place or as the
  // default of a type parameter that isn't an alias's. The rules for written
  // types don't apply to it or to anything in it.
  AST_FLAG_BUILT_TYPE = AST_FLAG_MAY_CONTINUE,
  // On a desugared array literal's TK_SEQ: eligible for constant array codegen.
  // On a specialization in a TK_METHODGROUP, the bit is
  // AST_FLAG_COVERED_SHARED.
  // On a type, it's AST_FLAG_NOT_CONSTRUCTABLE. On a TK_TYPE, which defines a
  // type alias, it's AST_FLAG_UNDECIDED_MEMBERS.
  AST_FLAG_CONST_ARRAY  = 0x10000000,
  // On a TK_TYPE only (disjoint from the nodes around this). As for
  // AST_FLAG_RELATED_MEMBERS, but for members for which the compiler can't
  // decide whether one is a subtype of the other.
  AST_FLAG_UNDECIDED_MEMBERS = AST_FLAG_CONST_ARRAY,
  // On a type only (disjoint from TK_SEQ, TK_TYPEPARAM and specializations): it
  // never makes a type parameter constructable, whatever type it is. A type
  // argument of an alias or a lambda type gets the flag if it took the place of
  // a type parameter that isn't constructable, or of a union. That isn't so for
  // a reference to a copy of the same type parameter (program_alpha_origin). It
  // gets the flag only if the old reference had it. The type in a constraint
  // that the expansion of the alias makes from it has the flag too. So does a
  // constraint that was a union and became one type. A type with the flag and
  // the same one without it are different types. What merges or sorts types, or
  // finds a stored answer about constructability, has to compare the flag.
  // Subtyping doesn't depend on it.
  AST_FLAG_NOT_CONSTRUCTABLE = AST_FLAG_CONST_ARRAY,
  // On an inherited trailing IFTYPE_TRUE specialization in a TK_METHODGROUP
  // only (disjoint from TK_SEQ): earlier guards cover it, so it does not
  // replace the unguarded default (which has AST_FLAG_OVERRIDDEN_DEFAULT). It
  // stays as the trailing fallback, and can lack a body if ambiguous across
  // multiple traits.
  AST_FLAG_COVERED_SHARED = AST_FLAG_CONST_ARRAY,
  // To test for either of the two flags of a specialization that isn't expected
  // to run.
  AST_FLAG_CANT_RUN = AST_FLAG_COVERED_SHARED | AST_FLAG_NEVER_HOLDS,
  // Compiler-generated: an add_comparable eq/ne method, the method that reach
  // makes from a default argument, or a type that the compiler writes from
  // types the program wrote. Read this flag only on methods and types: on the
  // else clause of a repeat loop or a try the same bit is
  // AST_FLAG_IMPLICIT_ELSE, and on an expression in a method body it's
  // AST_FLAG_APPENDED_NONE.
  AST_FLAG_SYNTHESIZED  = 0x20000000,
  // On the else None that the sugar pass writes for a repeat loop, or a try
  // with a then clause, that has no else clause. It's part of the program only
  // if something reaches it: see repeat_has_else and try_has_else. Read it only
  // on that else clause.
  AST_FLAG_IMPLICIT_ELSE = AST_FLAG_SYNTHESIZED,
  // On the None that sugar_fun_body appends to the body of a function that
  // returns None. Read it only on an expression in a sequence.
  AST_FLAG_APPENDED_NONE = AST_FLAG_SYNTHESIZED,
  // An object literal's type, constructor call or member.
  // On a TK_UNIONTYPE, the bit is AST_FLAG_GATHERED_UNION.
  AST_FLAG_OBJECT_LITERAL = 0x80000000u,
  // On a TK_UNIONTYPE only (disjoint from classes, calls and members).
  // type_union_gather or type_join_gather made the type, and
  // type_union_complete or type_join_complete hasn't joined the tuples in it
  // yet.
  AST_FLAG_GATHERED_UNION = AST_FLAG_OBJECT_LITERAL,
};

DECLARE_LIST(astlist, astlist_t, ast_t);

ast_t* ast_new(token_t* t, token_id id);
ast_t* ast_blank(token_id id);
ast_t* ast_token(token_t* t);
ast_t* ast_from(ast_t* ast, token_id id);

/**
 * Create a new TK_ARROW node at the position of `orig` with children `left`
 * and `right`. If `orig` has AST_FLAG_ARROW_BUILT, the new arrow gets it. If
 * `orig` has a view context, the new arrow gets a copy. Parented `left` and
 * `right` nodes are duplicated; unattached nodes are attached directly. A
 * `left` that isn't `orig`'s own left side is the caller's to mark with
 * ast_arrow_mark_provenance. `orig` must have no whole-type `!` or `^` steps:
 * rebuild such an arrow with viewpoint_rebuild_arrow.
 */
ast_t* ast_from_arrow(ast_t* orig, ast_t* left, ast_t* right);

/**
 * The TK_VIEWCTX child of an arrow, or NULL. An arrow's view context records
 * the tuple elements around the arrow's leaf. Whether an `iso^` or `trn^` left
 * side adapts the leaf as `val` depends on these elements. The context holds
 * the leaf, or TK_NONE when the leaf is the arrow's right side. Then it holds
 * TK_VIEWSEGs, each for some of the tuples around the leaf. A segment holds its
 * gate: a type that is non-sendable wherever the segment counts, or TK_NONE
 * when the segment always counts. After the gate comes either a TK_VIEWSIBS or
 * a TK_VIEWFORCED. A TK_VIEWSIBS lists the types in the other elements of the
 * segment's tuples that can be non-sendable, once each. A nested tuple, a union
 * or an alias there is listed as its parts. The order has no meaning. A
 * TK_VIEWFORCED stands for a sibling that is non-sendable at every
 * instantiation. An arrow inside a sibling also gets one where its own siblings
 * can't change the downgrade of the arrow that holds the sibling.
 * viewpoint_settle gives one to some arrows that keep their left origin.
 *
 * viewpoint_type evaluates an inner arrow before an outer one adapts what the
 * inner one gives. So each context that it makes has at most one segment, which
 * has no gate.
 */
ast_t* ast_arrow_view_ctx(ast_t* arrow);

/**
 * Whether `view_ctx`, a TK_VIEWCTX, has no leaf and no siblings. An arrow never
 * holds an empty context.
 */
bool ast_view_ctx_is_empty(ast_t* view_ctx);

/**
 * Attach `view_ctx`, an unattached TK_VIEWCTX, as the last child of `arrow`,
 * which must not have a view context yet. No pass visits it: it is recorded
 * as past every pass, as an arrow's TK_VIEWMODS is.
 */
void ast_arrow_set_view_ctx(ast_t* arrow, ast_t* view_ctx);

/**
 * Set AST_FLAG_ARROW_BUILT on `arrow` if its left side is a TK_ARROW, a
 * TK_DISPATCHTHIS, a TK_DISPATCHTHIS_KEPT, a TK_NOMINAL, a TK_UNIONTYPE, a
 * TK_ISECTTYPE, a TK_TYPEALIASREF, a TK_TYPEPARAMREF or a TK_TAG. The flatten
 * pass then accepts a left side that a program can't write: a tag, a class
 * type, a viewpoint, a dispatched `this` origin, a union, or any type
 * parameter. Call it only when the compiler made the left side, or when the
 * arrow is a copy of a written one whose original the flatten pass checks. An
 * arrow that already has the flag is not written to.
 */
void ast_arrow_mark_provenance(ast_t* arrow);

/**
 * Whether the left side of `arrow` is one of the types that
 * ast_arrow_mark_provenance marks and the arrow has no AST_FLAG_ARROW_BUILT.
 * Then the program wrote it, and the flatten pass checks it.
 */
bool ast_arrow_has_unbuilt_left(ast_t* arrow);
ast_t* ast_from_string(ast_t* ast, const char* name, strtable_t* strtab);
ast_t* ast_from_int(ast_t* ast, uint64_t value);

/**
 * A new TK_CAPENTRY node at the position of `ast`, whose integer value holds
 * a recorded capability change.
 */
ast_t* ast_from_capentry(ast_t* ast, uint64_t low, uint64_t high);

/**
 * A new TK_ARGINDEX node at the position of `ast`, whose integer value is a
 * 0-based parameter index.
 */
ast_t* ast_from_argindex(ast_t* ast, size_t index);
ast_t* ast_from_float(ast_t* ast, double value);

/**
 * Returns `TK_EPHEMERAL` if bare capability node `ast` carries an ephemeral
 * child (valid only on `TK_ISO` or `TK_TRN`), or `TK_NONE` otherwise.
 */
token_id ast_bare_cap_eph(ast_t* ast);

/**
 * Builds a bare capability node at `pos` with capability `cap` and optional
 * `TK_EPHEMERAL` child `eph` (valid only when `cap` is `TK_ISO` or `TK_TRN`).
 */
ast_t* ast_from_bare_cap(ast_t* pos, token_id cap, token_id eph);

/** Copy a subtree, keeping existing `ast_data` and symbol-table pointers into
 * the original tree except inside `TK_PARAM` default-argument expressions,
 * which are closed onto their own copies, and on `TK_TRAIT`/`TK_INTERFACE`
 * nodes, whose `ast_data` is cleared to `NULL` so copies do not alias the
 * original's template map. Duplicating a default-argument subtree directly
 * (outside its `TK_PARAM`) still requires `ast_dup_closed`.
 */
ast_t* ast_dup(ast_t* ast);

/** Copy a subtree so that the copy refers to its own nodes: every data pointer
 * and symbol table entry that points at a node of the original subtree points
 * at the corresponding node of the copy. Pointers that leave the subtree are
 * kept, and so is the data of a TK_SEQ, which can be the method that a default
 * argument was copied from; `TK_TRAIT` and `TK_INTERFACE` copies have
 * `ast_data` cleared to `NULL` so they do not alias the original's template
 * map. A plain ast_dup keeps them pointing into the original, except inside
 * TK_PARAM default-argument expressions.
 */
ast_t* ast_dup_closed(ast_t* ast);

/** Copy a subtree like `ast_dup_closed`, replacing child `skip_index` with a
 * `TK_NONE` placeholder instead of copying it. `ast` is not modified. Entries
 * in the copy's root symbol table whose definitions lie within the skipped
 * child are removed, and nodes inside the skipped child are not remapped into
 * the copy. Callers must pass `skip_index < ast_childcount(ast)` and skip only
 * a child that neither `ast->data` nor any non-skipped subtree points into.
 */
ast_t* ast_dup_closed_without_child(ast_t* ast, size_t skip_index);

/** Partially copy a node and selected children/metadata (`dup_child[i]` selects
 * each child). Follows `ast_dup` pointer retention, closing `TK_PARAM` child 2
 * (default-argument expression) when `dup_child[2]` is true.
 */
ast_t* ast_dup_partial(ast_t* ast, bool* dup_child, bool dup_type,
  bool dup_annotation, bool dup_symtab);
void ast_scope(ast_t* ast);
/** Free and detach `ast`'s symbol table if it has one; no-op otherwise. */
void ast_unscope(ast_t* ast);
bool ast_has_scope(ast_t* ast);
void ast_set_scope(ast_t* ast, ast_t* scope);

/**
 * Give `ast` the parent `parent` without making it a child of `parent`. So code
 * that looks for the nodes around `ast` finds the ones around `parent`, which
 * isn't changed and can be frozen. `ast` can't have a parent already. Free it
 * with ast_free: ast_free_unattached doesn't free a node with a parent.
 */
void ast_set_unlisted_parent(ast_t* ast, ast_t* parent);
// The lexical scope link, including the retained scope of an orphaned node.
ast_t* ast_scope_parent(ast_t* ast);
symtab_t* ast_get_symtab(ast_t* ast);
ast_t* ast_setid(ast_t* ast, token_id id);
void ast_setpos(ast_t* ast, source_t* source, size_t line, size_t pos);

token_id ast_id(ast_t* ast);
size_t ast_line(ast_t* ast);
size_t ast_pos(ast_t* ast);
size_t ast_len(ast_t* ast);
// The part of ast_len that is on the line of the node's position.
size_t ast_len_on_line(ast_t* ast);
source_t* ast_source(ast_t* ast);

void* ast_data(ast_t* ast);
ast_t* ast_setdata(ast_t* ast, void* data);
bool ast_canerror(ast_t* ast);
void ast_seterror(ast_t* ast);
bool ast_cansend(ast_t* ast);
void ast_setsend(ast_t* ast);
bool ast_mightsend(ast_t* ast);
void ast_setmightsend(ast_t* ast);
void ast_clearmightsend(ast_t* ast);

// Record what the parser left out before later passes supply defaults.
// A nominal has no result child. Pass NULL for it.
void ast_record_omissions(ast_t* ast, ast_t* cap, ast_t* result);
bool ast_omitted_cap(ast_t* ast);
bool ast_omitted_result(ast_t* ast);

void ast_inheritflags(ast_t* ast);
void ast_inheritflags_from(ast_t* ast, ast_t* child);
int ast_checkflag(ast_t* ast, uint32_t flag);
void ast_setflag(ast_t* ast, uint32_t flag);
void ast_clearflag(ast_t* ast, uint32_t flag);

/**
 * Sets `flag` on `ast` and on every node below it.
 */
void ast_setflag_tree(ast_t* ast, uint32_t flag);
void ast_resetpass(ast_t *ast, uint32_t flag);

const char* ast_get_print(ast_t* ast);

/// token_print_to for the token of `ast`.
const char* ast_get_print_to(ast_t* ast, char* buffer);
const char* ast_name(ast_t* ast);
const char* ast_nice_name(ast_t* ast);

/** Whether `ast` refers to the type parameter that a lambda type or a literal's
 * type has for the `this` of the method around it. See replace_thistype in
 * pass/sugar.c and bind_enclosing_this in expr/lambda.c.
 */
bool ast_is_enclosing_this(ast_t* ast);

/// Whether `ast` is that type parameter.
bool ast_is_enclosing_this_param(ast_t* ast);

/** Record in `param`, a type parameter for the `this` of a method, where the
 * receiver capability of the method is. `cap` is a node at that position, or
 * NULL to record nothing. A type parameter for a `this` has no default type
 * argument, so the empty node for it has the position.
 */
void ast_set_enclosing_cap(ast_t* param, ast_t* cap);

/** A node at the position that ast_set_enclosing_cap recorded in `param`. Only
 * its position means something. NULL if there is none.
 */
ast_t* ast_enclosing_cap(ast_t* param);
void ast_set_nice_name(ast_t* ast, const char* nice, strtable_t* strtab);
size_t ast_name_len(ast_t* ast);
void ast_set_name(ast_t* ast, const char* name, strtable_t* strtab);
void ast_set_name_len(ast_t* ast, const char* name, size_t len,
  strtable_t* strtab);
// Set the name of 'ast' to the name of 'left' followed by the name of 'right'.
// 'ast' can be 'left' or 'right'. Also set the source length of 'ast' to go from
// its position to the end of 'right'. So 'ast' needs its position before this.
void ast_set_name_concat(ast_t* ast, ast_t* left, ast_t* right,
  strtable_t* strtab);
double ast_float(ast_t* ast);
lexint_t* ast_int(ast_t* ast);
ast_t* ast_type(ast_t* ast);
void ast_settype(ast_t* ast, ast_t* type);
ast_t* ast_annotation(ast_t* ast);
void ast_setannotation(ast_t* ast, ast_t* annotation);
ast_t* ast_consumeannotation(ast_t* ast);
/** Add an internal annotation (a name starting with "ponyint") to a node the
 * compiler made or changed.
 */
void ast_add_internal_annotation(ast_t* ast, const char* name,
  strtable_t* strtab);
bool ast_has_annotation(ast_t* ast, const char* name, strtable_t* strtab);
uint16_t ast_mutation_exclusions(ast_t* ast);
void ast_exclude_mutations(ast_t* ast, uint16_t categories);
bool ast_annotation_value(ast_t* ast, const char* name, strtable_t* strtab,
  lexint_t** value);
void ast_erase(ast_t* ast);

ast_t* ast_nearest(ast_t* ast, token_id id);

ast_t* ast_parent(ast_t* ast);
ast_t* ast_child(ast_t* ast);
ast_t* ast_childidx(ast_t* ast, size_t idx);
ast_t* ast_childlast(ast_t* ast);
size_t ast_childcount(ast_t* ast);

/** Return true if `ast` is a TK_DISPATCHTHIS or TK_DISPATCHTHIS_KEPT node. */
static inline bool ast_is_dispatch_this(ast_t* ast)
{
  if(ast == NULL)
    return false;

  token_id id = ast_id(ast);
  return (id == TK_DISPATCHTHIS) || (id == TK_DISPATCHTHIS_KEPT);
}

/** Return true if `ast` is a TK_DISPATCHTHIS_KEPT node (`.>` or `~`). */
static inline bool ast_dispatch_this_kept(ast_t* ast)
{
  return (ast != NULL) && (ast_id(ast) == TK_DISPATCHTHIS_KEPT);
}

/** The number of nodes in the tree `ast`, `ast` itself included. */
size_t ast_nodecount(ast_t* ast);

/// The number of nodes in the tree, or a number larger than `limit` if there
/// are more than that. Stops counting then.
size_t ast_nodecount_bounded(ast_t* ast, size_t limit);
ast_t* ast_sibling(ast_t* ast);
ast_t* ast_previous(ast_t* ast);
size_t ast_index(ast_t* ast);

ast_t* ast_get(ast_t* ast, const char* name);

/** The definition of `name` in the scope that `ast` itself has, or NULL. Unlike
 * ast_get, this doesn't look in the enclosing scopes. `ast` can be immutable.
 */
ast_t* ast_get_own(ast_t* ast, const char* name);

/** Whether `ast` is the sequence that the sugar pass puts around a copy of a
 * field initialiser. See AST_FLAG_TYPE_FIELD_INIT.
 */
bool ast_is_type_field_init(ast_t* ast);

/** Whether `ast` is in a field initialiser that the sugar pass copied into a
 * constructor, and not in a method inside that initialiser.
 */
bool ast_in_type_field_init(ast_t* ast);

/** Mark `ast` and its children as code that the compiler copies to several
 * places, so that an error that is the same in each copy is reported once.
 * `copy_kind` says which errors are the same. A node made from a marked one,
 * such as a literal's anonymous type, is marked too. This replaces the marks
 * that they have.
 */
void ast_set_copy_kind(ast_t* ast, copy_kind_t copy_kind);

/** As ast_set_copy_kind, but does nothing if `ast` itself already has a mark.
 * Mark outer code before the code in it, so that the outer mark stays. In a
 * field initialiser, which is COPY_SAME, a match capture can then have an error
 * for only one of its types.
 */
void ast_mark_copied(ast_t* ast, copy_kind_t copy_kind);

/// The mark that ast_set_copy_kind gave `ast`, or COPY_NONE.
copy_kind_t ast_copy_kind(ast_t* ast);

ast_t* ast_get_case(ast_t* ast, const char* name, strtable_t* strtab);
bool ast_set(ast_t* ast, const char* name, ast_t* value, sym_status_t status,
  bool allow_shadowing, strtable_t* strtab);
bool ast_within_scope(ast_t* outer, ast_t* inner, const char* name);

/** Whether `ast` is `outer` or a node below it. */
bool ast_is_within(ast_t* ast, ast_t* outer);

/** Whether `ast` is in a part of `method` that its iftype guard covers: the
 * body or a default argument, which are used only where the guard holds. The
 * method's own parameter types aren't counted: a specialization's parameter
 * types must equal the unguarded method's. False when `method` is NULL, isn't
 * a guarded method, or `ast` isn't below it.
 */
bool ast_under_method_guard(ast_t* method, ast_t* ast);

/** The next `try` or `with` block, from `from` out, whose cleanup clause
 * `jump` runs: the `then` clause of a TK_TRY or TK_TRY_NO_CHECK, or the
 * dispose clause of a TK_DISPOSING_BLOCK. `jump` is a TK_BREAK, TK_CONTINUE
 * or TK_RETURN. `from` is `jump` or a block that an earlier call returned.
 * Returns NULL when no further block lies between `from` and the jump's
 * target: the loop for a break or a continue, the method for a return. Also
 * returns NULL when leaving a statically unreachable `repeat` `until`
 * condition, because jumps inside that condition do not run cleanup clauses
 * outside the `repeat` loop. Whether that condition is unreachable is final
 * after the expr pass visits the `repeat` loop's body.
 */
ast_t* ast_jump_next_cleanup(ast_t* jump, ast_t* from);

void ast_clear(ast_t* ast);
void ast_clear_local(ast_t* ast);

ast_t* ast_add(ast_t* parent, ast_t* child);
ast_t* ast_add_sibling(ast_t* older_sibling, ast_t* new_sibling);
ast_t* ast_pop(ast_t* ast);
ast_t* ast_append(ast_t* parent, ast_t* child);
ast_t* ast_list_append(ast_t* parent, ast_t** last_pointer, ast_t* new_child);
void ast_remove(ast_t* ast);
void ast_swap(ast_t* prev, ast_t* next);

/** Detach ast from the tree, leave a TK_NONE node in its place, and return
 * ast. The caller owns ast and must attach it: attaching a node that has no
 * parent adds the node itself, not a copy. ast also loses its link to the
 * sibling after it. Use it to move a subtree that the scope pass has run on.
 * Symbol table entries for the subtree's locals, and data pointers such as
 * those of type parameter references, point at the subtree's nodes. A copy
 * leaves them pointing at the original, which is then freed.
 */
ast_t* ast_take(ast_t* ast);
// Put 'next' in place of '*prev' and free '*prev'. 'next' takes the parent
// and scope of '*prev', or only its scope when '*prev' has no parent.
void ast_replace(ast_t** prev, ast_t* next);
void ast_reorder_children(ast_t* ast, const size_t* new_order,
  ast_t** shuffle_space);
void ast_free(ast_t* ast);
void ast_free_unattached(ast_t* ast);

bool ast_is_frozen(ast_t* ast);
void ast_freeze(ast_t* ast);

void ast_print(ast_t* ast, size_t width);
void ast_printverbose(ast_t* ast);
void ast_fprint(FILE* fp, ast_t* ast, size_t width);
void ast_fprintverbose(FILE* fp, ast_t* ast);
const char* ast_print_type(ast_t* type, strtable_t* strtab);

/** Add what ast_print_type returns to `buffer`, without a change to a string
 * table.
 */
void ast_print_type_to(printbuf_t* buffer, ast_t* type);

/**
 * The type of a TK_LAMBDA or TK_BARELAMBDA without the capability of the
 * object, for diagnostics and tools.
 */
const char* ast_print_lambda(ast_t* lambda, strtable_t* strtab);
const char* ast_print_type_no_cap(ast_t* type, strtable_t* strtab);

void ast_error(errors_t* errors, ast_t* ast, const char* fmt, ...)
  __attribute__((format(printf, 3, 4)));
void ast_error_continue(errors_t* errors, ast_t* ast, const char* fmt, ...)
  __attribute__((format(printf, 3, 4)));
void ast_error_frame(errorframe_t* frame, ast_t* ast, const char* fmt, ...)
  __attribute__((format(printf, 3, 4)));

// Foreach macro, will apply macro M to each of up to 30 other arguments
#define FOREACH(M, ...) \
  EXPAND(FE(__VA_ARGS__, M, M, M, M, M, M, M, M, M, M, M, M, M, M, M, M, \
    M, M, M, M, M, M, M, M, M, M, M, M, M, M, NOP, NOP, NOP, NOP, NOP, NOP, \
    NOP, NOP, NOP, NOP, NOP, NOP, NOP, NOP, NOP, NOP, NOP, NOP, NOP, NOP, \
    NOP, NOP, NOP, NOP, NOP, NOP, NOP, NOP, NOP, NOP))
#define FE( \
  A0, A1, A2, A3, A4, A5, A6, A7, A8, A9, A10, A11, A12, A13, A14, A15, \
  A16, A17, A18, A19, A20, A21, A22, A23, A24, A25, A26, A27, A28, A29, \
  M0, M1, M2, M3, M4, M5, M6, M7, M8, M9, M10, M11, M12, M13, M14, M15, \
  M16, M17, M18, M19, M20, M21, M22, M23, M24, M25, M26, M27, M28, M29, ...) \
  M0(A0) M1(A1) M2(A2) M3(A3) M4(A4) M5(A5) M6(A6) M7(A7) M8(A8) M9(A9) \
  M10(A10) M11(A11) M12(A12) M13(A13) M14(A14) M15(A15) M16(A16) M17(A17) \
  M18(A18) M19(A19) M20(A20) M21(A21) M22(A22) M23(A23) M24(A24) M25(A25) \
  M26(A26) M27(A27) M28(A28) M29(A29)

#define NOP(x)
// We need this, because MSVC/MSVC++ treats __VA_ARGS__ as single argument if
// passed to another macro
#define EXPAND(x) x

typedef ast_t* ast_ptr_t; // Allows easier decalaration of locals
#define ADDR_AST(x) &x,

void ast_get_children(ast_t* parent, size_t child_count,
  ast_t*** out_children);

#define AST_GET_CHILDREN(parent, ...) \
  ast_ptr_t __VA_ARGS__; \
  AST_GET_CHILDREN_NO_DECL(parent, __VA_ARGS__)

#define AST_GET_CHILDREN_NO_DECL(parent, ...) \
  { \
    ast_t** children[] = { FOREACH(ADDR_AST, __VA_ARGS__) NULL }; \
    ast_get_children(parent, (sizeof(children) / sizeof(ast_t**)) - 1, \
      children); \
  }


void ast_extract_children(ast_t* parent, size_t child_count,
  ast_t*** out_children);

#define AST_EXTRACT_CHILDREN(parent, ...) \
  ast_ptr_t __VA_ARGS__; \
  { \
    ast_t** children[] = { FOREACH(ADDR_AST, __VA_ARGS__) NULL }; \
    ast_extract_children(parent, (sizeof(children)/sizeof(ast_t**)) - 1, \
      children); \
  }

// AST_FLAG_WRITTEN_AS_UNION shares the AST_FLAG_IMPORT bit with
// AST_FLAG_WRITTEN_CAP (on capability tokens) and AST_FLAG_ENCLOSING_THIS (on
// TK_THISTYPE), so only inspect or set it on type nodes that can carry it.
static inline bool ast_can_carry_written_as_union(token_id id)
{
  switch(id)
  {
    case TK_NOMINAL:
    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
      return true;

    default:
      return false;
  }
}

PONY_EXTERN_C_END
#endif
