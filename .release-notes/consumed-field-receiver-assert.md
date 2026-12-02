## Fix compiler crash on consumed-field check with parameter or expression receiver

A Pony program can consume a `var` field and reassign it in the same expression. Previously, the compiler aborted with an assertion failure when the reassignment expression or a called method accessed a `var` field of the same name on a parameter or an expression receiver (such as `m.c` or `get_obj().c`). This abort happened even when the receiver had a different type with the same field name.

The compiler now compiles these `var` field accesses on different types instead of aborting. For accesses on the consumed field's owner type, the compiler reports `Cannot reference consumed field or a field of the same type after consume or in any function called.` instead of aborting.
