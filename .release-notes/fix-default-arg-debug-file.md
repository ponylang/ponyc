## Fix debug info for a default argument declared in another file

The debug info for a default argument gave the caller's file with the default argument's line number. When the default was declared in a different file from the call, debuggers showed a line that doesn't exist or an unrelated line, and you couldn't set a breakpoint on the default where it's written. Debuggers now show the file and line where the default argument is written, and a breakpoint there stops in the default argument's code.
