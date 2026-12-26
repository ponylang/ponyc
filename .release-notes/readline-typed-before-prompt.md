## Fix `Readline` losing or misplacing what you type before the prompt

If you typed while a program that uses `Readline` still handled an earlier line, the text could end up in the wrong place or get lost:

- What you typed after the prompt could go in front of what you had typed before it. For example, you paste two lines and the start of a third, `thr`, and then type `ee`. The program got `eethr`. It now gets `three`.
- A backspace could do nothing in a line that you started before the prompt came.
- If you looked at an earlier line in the history when a pasted line was handled, you couldn't get back to the text that you were typing.
