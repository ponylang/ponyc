## Keep untyped lambda parameter inference when a generic call fails

Previously, when a generic method or constructor call failed before its type arguments were applied (for example, because of too many arguments, a bad named argument, failed inference, or a constraint violation), the compiler reported a fatal error ("a lambda parameter must specify a type or be inferable from context") on an untyped lambda argument even when the callee parameter's written lambda type did not use any type parameter. Because that error is fatal, the compiler stopped before reporting later errors in the program.

Now, the compiler infers an untyped lambda argument's parameter and return types from the callee parameter's concrete lambda type even when the enclosing generic call fails, and continues reporting subsequent errors in the program.
