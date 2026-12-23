use @pass_opt_new[Pointer[_PassOpt] tag]()
use @pass_opt_free[None](options: Pointer[_PassOpt] tag)
use @pass_opt_set_limit[None](options: Pointer[_PassOpt] tag, limit: I32)
use @pass_opt_set_verbosity[None](
  options: Pointer[_PassOpt] tag,
  verbosity: I32)
use @pass_opt_set_release[None](options: Pointer[_PassOpt] tag, release: Bool)
use @pass_opt_user_flags[Pointer[_UserFlags] ref](
  options: Pointer[_PassOpt] tag)
use @pass_opt_errors[Pointer[_Errors] tag](options: Pointer[_PassOpt] tag)
use @pass_opt_strtab[Pointer[_StrTable] tag](options: Pointer[_PassOpt] tag)
use @pass_opt_take_strtab[Pointer[_StrTable] tag](
  options: Pointer[_PassOpt] tag)
use @ast_passes_program[Bool](
  program: Pointer[_AST] val,
  options: Pointer[_PassOpt] tag)

type PassId is
  ( PassParse      | PassSyntax         | PassSugar
  | PassScope      | PassImport         | PassNameResolution
  | PassTypeAliasRecursion | PassFlatten | PassTraits
  | PassRefer      | PassExpr           | PassCompleteness
  | PassVerify     | PassFinaliser      | PassC
  | PassReach      | PassPaint          | PassLLVMIR
  | PassBitcode    | PassAll )

primitive PassParse
  """
  Source text to raw AST. Some illegal syntax is kept
  for better error reporting in later passes.
  """
  fun apply(): I32 => 0

primitive PassSyntax
  """
  Validates syntax the parser deliberately allowed.
  After this pass the AST is syntactically correct.
  """
  fun apply(): I32 => 1

primitive PassSugar
  """
  Expands shorthand: default capabilities, implicit
  return values, else blocks, for-to-while rewrites.
  """
  fun apply(): I32 => 2

primitive PassScope
  """
  Populates symbol tables for types, fields, methods,
  and locals. Loads used modules.
  """
  fun apply(): I32 => 3

primitive PassImport
  """
  Imports symbols from modules used without an alias.
  Deferred from the scope pass to handle circular
  module dependencies.
  """
  fun apply(): I32 => 4

primitive PassNameResolution
  """
  Resolves nominal type references to their
  definitions.
  """
  fun apply(): I32 => 5

primitive PassTypeAliasRecursion
  """
  Rejects type aliases that refer to themselves.
  """
  fun apply(): I32 => 6

primitive PassFlatten
  """
  Flattens nested union and intersection types. Also
  validates constructor capabilities and embedded
  field types.
  """
  fun apply(): I32 => 7

primitive PassTraits
  """
  Adds methods inherited from traits and interfaces,
  including default bodies.
  """
  fun apply(): I32 => 8

primitive PassRefer
  """
  Resolves references via symbol tables and tracks
  consume and assignment ordering.
  """
  fun apply(): I32 => 9

primitive PassExpr
  """
  Type-checks all expressions and confirms type
  safety. Also applies sugar that needs type
  information.
  """
  fun apply(): I32 => 10

primitive PassCompleteness
  """
  Checks definite assignment, consumes and constructor field completeness in
  method bodies and default arguments. While a field is consumed, also checks
  the code that runs, including the methods it calls. Runs after provided method
  bodies are attached and before verification.
  """
  fun apply(): I32 => 11

primitive PassVerify
  """
  Checks not intrinsic to type resolution: run after
  expression typing, before code generation. Does not
  mutate AST structure.
  """
  fun apply(): I32 => 12

primitive PassFinaliser
  """
  Checks that `_final` methods do not create actors
  or send messages.
  """
  fun apply(): I32 => 13

primitive PassC
  """
  Compiles C shim sources (.c files next to .pony
  files) with embedded clang.
  """
  fun apply(): I32 => 14

primitive PassReach
  """
  Determines which types and methods are reachable
  from the program entry point.
  """
  fun apply(): I32 => 15

primitive PassPaint
  """
  Assigns vtable indices to methods.
  """
  fun apply(): I32 => 16

primitive PassLLVMIR
  """
  Generates LLVM IR from the typed AST.
  """
  fun apply(): I32 => 17

primitive PassBitcode
  """
  Emits per-module bitcode files.
  """
  fun apply(): I32 => 18

primitive PassAll
  """
  Limit value: compile through all passes.
  """
  fun apply(): I32 => 19

primitive _StrTable
  """
  Opaque handle to libponyc's strtable_t, the interned-string table.
  """

primitive _PassOpt
  """
  Opaque handle to libponyc's pass_opt_t. Read and set its fields with the
  pass_opt_* functions.
  """
