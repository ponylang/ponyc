## Fix `cli` rejecting help and options after a subcommand

If a command in `cli` had a required option and subcommands, `CommandParser` looked for that option as soon as it got to the subcommand. For a program `tool` with a required option `--server` and a subcommand `get`, these command lines gave the error `missing value for required option`:

```
tool help
tool help get
tool get --help
tool get --server=example.com
```

The first three now show the help, and the last one works like `tool --server=example.com get`.

There was also a problem with `string_seq` options of the parent command that have a value in the environment. If you gave the option after the subcommand, you got the value from the environment as well. Now you only get the values on the command line, as you do if you give the option before the subcommand.

The help option can no longer come from the environment. Before, `TOOL_HELP=true` made `tool` show the help instead of running a subcommand, but it had no effect without a subcommand.
