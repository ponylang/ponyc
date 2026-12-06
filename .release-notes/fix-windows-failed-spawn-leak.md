## Fix a memory leak when a process fails to start on Windows

On Windows, each time `ProcessMonitor` failed to start a process, for example because of a bad executable format, an invalid working directory or access denied, the runtime leaked the buffer holding Windows' error message. A program that kept retrying a failing spawn grew without bound. A failed start no longer leaks memory.
