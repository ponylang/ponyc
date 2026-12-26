## Fix `pony-dep` waiting 60 seconds when a server closes the connection early

If a server closed the connection before a download was complete, `pony-dep` waited for 60 seconds and then reported "no data received for 60 seconds". It now reports "connection closed before the download finished" at once.
