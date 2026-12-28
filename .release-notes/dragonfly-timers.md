## Fix timers firing at the wrong time on DragonFly BSD

On DragonFly BSD, a timer kept its old time if you changed it while it was running. If you gave `Timers` a timer for 5 seconds and then one for 100 milliseconds, the second one could take more than 2 seconds to fire.

The idle timeout of a TCP connection had the same problem. It could fire while the connection was still sending or receiving data.

Timers now fire at the right time.
