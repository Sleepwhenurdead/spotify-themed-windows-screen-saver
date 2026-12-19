# Aurora Drift

The first, simpler screensaver from this project. It draws colorful glowing particles drifting along a slowly
shifting current, with no music features.

![Aurora Drift](preview.png)

Build it with MinGW-w64:

```sh
x86_64-w64-mingw32-gcc -O2 -std=c99 -mwindows -static -s aurora.c -o AuroraDrift.scr -lm
```
