## Fix file descriptor leak in Directory.entries

On Linux and the BSDs, `Directory.entries` leaked a file descriptor each time it failed to open the directory listing after it opened the directory itself. The usual cause of that failure is running out of memory. Each failed call kept one descriptor open for the life of the program. `Directory.entries` now closes the descriptor before it raises an error.
