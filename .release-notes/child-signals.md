## Stop StartProcess children from inheriting the runtime's signal handling

On Linux, macOS and the BSDs, a child started with `StartProcess` inherited signal state that the Pony runtime set up for itself. Two problems resulted.

First, on Linux, a signal sent to the child before it started its program could run the runtime's handler, and the child carried on as if no signal had arrived. So `dispose()` could fail to stop a child just started by a program with a `SignalHandler` for SIGTERM. The program's `SignalHandler` for SIGTERM ran instead, as if the program itself had received SIGTERM.

Second, signals the runtime ignores stayed ignored in the child's program: SIGPIPE everywhere, and on macOS and the BSDs every signal the program subscribes to with a `SignalHandler`. A child running `yes | head -1` saw its `yes` fail with "Broken pipe" instead of exiting on SIGPIPE. On macOS and the BSDs, a program with a SIGTERM handler started children that ignored SIGTERM, so `dispose()` didn't stop them.

Now the child starts with each signal disposition the program had before the runtime changed it. No runtime signal handler runs in the child. A signal the program started with ignored, as under `nohup`, stays ignored in the child.

Some children now act differently:

- A child that writes to its stdout or stderr after `dispose()` now gets SIGPIPE, unless the program started with SIGPIPE ignored. `dispose()` closes the pipes. A child that handles SIGTERM and prints while it cleans up now dies from SIGPIPE at that write instead of getting a write error.
- On macOS and the BSDs, a program that subscribes to a signal such as SIGINT, SIGHUP, SIGTSTP or SIGQUIT no longer starts children that ignore it. Ctrl-C, Ctrl-Z and a terminal hangup now stop or suspend the children too, as they already did on Linux.
- On Linux, a program started with a signal ignored that also subscribes to it used to start children with the default disposition for that signal. Now those children keep the ignore, as they already did on macOS and the BSDs. A shell without job control, such as one running a script, starts a background job with SIGINT and SIGQUIT ignored, for example. If the signal is SIGTERM, `dispose()`, which sends SIGTERM, no longer stops such a child. A program started with SIGTERM ignored that doesn't subscribe to it already had this behavior.

A child started at the same moment the program makes its first subscription to a signal, or disposes of its last one, can still get the wrong disposition for that signal.
