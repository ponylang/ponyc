## Fix pony-lsp using the wrong columns after a character that isn't ASCII

If a line had a character like `é` or `☺` in it, pony-lsp used the wrong columns for everything after it on that line. A rename changed the wrong code there, an error was marked too far to the right, and hover or go to definition could be about something other than what's at your cursor. Now the columns are right. Only an error far into a very long line, after more than 1,000 bytes, can still be marked too far to the right.
