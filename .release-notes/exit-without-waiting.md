## Stop Pony programs from waiting up to a second to exit

A Pony program waited at exit for runtime threads that were sleeping, and nothing cut those sleeps short. The tracing thread, which every program starts whether or not it traces anything, slept for up to 640 ms. The pinned actor thread and idle scheduler threads slept for up to 500 ms. A program that finished its work in 80 ms could take 300 ms in all, and one that ran for a third of a second took more than a second.

Programs now exit much sooner. In our measurements, a program whose last work ran on its first scheduler thread exited within a few milliseconds of finishing it. One whose last work ran on another scheduler thread exited about 100 ms after, down from 0.5 to 1.1 s. While tracing is off, the tracing thread no longer polls.

When every scheduler thread is idle, new work now starts promptly. Before, it could wait up to 500 ms before an idle scheduler thread ran it, and work for a pinned actor could wait the same way on the pinned actor thread.

None of this holds on macOS older than 14.4, because the system function that ends a sleep early first shipped in macOS 14.4. There, idle scheduler threads and the pinned actor thread still sleep for up to 500 ms before they exit or pick up new work, and the tracing thread for up to 640 ms.

On Windows, idle scheduler threads and the pinned actor thread now run asynchronous procedure calls (APCs) that FFI code queues to them only when their wait ends, up to 500 ms later. Before, they ran them as soon as they were queued.
