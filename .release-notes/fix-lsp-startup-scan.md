## Fix pony-lsp not starting with a missing workspace folder or with projects that link to each other

If one of your workspace folders didn't exist, pony-lsp refused to start for all of them. It now leaves that folder out, writes a warning to its log, and starts with the rest.

If projects had each other as dependencies through symlinks, pony-lsp could take forever to start, because it followed the links in circles. It no longer does that. On Windows, where pony-lsp doesn't resolve symlinks, it still does.

If two dependencies of your project used the same third one, only one of them got the dependencies of that third one. If you opened a file of the other, you could get an error that a package can't be loaded. The same happened if two dependencies used each other. pony-lsp now finds the packages in both cases.
