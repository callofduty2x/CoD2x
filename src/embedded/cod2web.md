# cod2web.html.gz

The demo player that the menu Demos opens in the web browser: the repository CoD2-Web built as one HTML file with only
the demo player, the movie editor and the Analysis mode. `mss32.dll` has it inside (`CMakeLists.txt`) and serves it with
[src/mss32/web_demo.cpp](../mss32/web_demo.cpp). Players get a new one only with a new version of CoD2x.

## Update

In CoD2-Web, on the commit to be released (with its submodule `core`):

```
pnpm install
pnpm build:cod2x D:\CoD2x\src\embedded\cod2web.html.gz
```

Then build CoD2x, play a demo from the menu and commit the file alone:
`Demo player: CoD2-Web <commit>, core <commit>`.

The commits it was built from are at the start of the file (`+` = with uncommitted changes, do not release it):

```
gzip -dc src/embedded/cod2web.html.gz | head -c 2000 | grep -a -o "CoD2-Web [0-9a-f+]*, core [0-9a-f+]*"
```

## What has to match

- The addresses in the comment of `web_demo.cpp` and in `docs/COD2X.md` of CoD2-Web. Both sides are in the same DLL, so an
  old player never meets a new server: change both and update the file in one commit.
- What CoD2x adds to the game and demos show (new fields of the network protocol, cvars sent by the server, new
  events, drawing). CoD2-Web has the list of the commits it has already taken over in `core/docs/notes/cod2x-port.md`; what is
  new since the last one: `git log <last commit>..main -- src/shared src/mss32`.
