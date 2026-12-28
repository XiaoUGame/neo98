# The picture for another program

With `NEO98_PICTURE_FILE` set to the path of a file, the host writes each new
frame of the Windows screen into that file, for another program to show. The
host installs no menu; with `SDL_VIDEODRIVER=dummy` it shows no window either.
It works for the normal machine and for a game machine (`--game-machine`).

The viewer makes the file, maps it and fills in `magic` and `bytes` before it
starts the host. `tools/host_picture.h` has the layout and is the only header a
viewer needs:

| Field | Written by | Meaning |
|---|---|---|
| `magic` | viewer | `HostPicture::Magic` |
| `bytes` | viewer | room for one picture; a larger frame is left out |
| `alive` | viewer | counted up while it shows the picture |
| `frame` | host | counted up with each new frame; the frame is in picture `frame & 1` |
| `size` | host | width and height of the two pictures |

The two pictures start at byte 4096, `bytes` apart: four bytes per pixel, blue
first, top row first, no gap between the rows. A frame equal to the one before
is not written again.

The host ends when `alive` has not changed for five seconds, or when the file
cannot be used. A viewer that was killed leaves no machine behind.

Only the picture goes this way. There is no input, and what the host itself
draws over the Windows screen (video in the window, the picture of the Glide
driver) is not in it.
