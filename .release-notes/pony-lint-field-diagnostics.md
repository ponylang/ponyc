## Fix duplicate pony-lint diagnostics for field initializers

If a field initializer contains a match that needs an `\exhaustive\` annotation, `pony-lint` used to report the missing annotation once for each constructor. It now reports it once for each match.
