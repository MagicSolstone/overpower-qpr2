# Third-party code

Our own code is under the [MIT licence](LICENSE). The files below are other
people's, kept unchanged in `src/decomp/vendor/`. Each is offered under a
choice of public domain (Unlicense) or an MIT licence; **we use them under the
MIT licences quoted here**. The full text of both alternatives is also at the
end of each file.

| File | What | Author | Version | Used under |
| --- | --- | --- | --- | --- |
| `stb_vorbis.c` | Ogg Vorbis decoder | Sean Barrett (nothings/stb) | v1.25 | MIT |
| `dr_mp3.h` | MP3 decoder (contains minimp3, CC0) | David Reid (mackron/dr_libs) | v0.7.5 (unreleased master of 2026-12-15) | MIT-0 |
| `dr_flac.h` | FLAC decoder | David Reid (mackron/dr_libs) | v0.13.5 (unreleased master of 2026-12-15) | MIT-0 |

They decode the song files a player puts in a music pack
([docs/music-format.md](docs/music-format.md)); they are never given game data.
They were downloaded on 2026-12-15 from the authors' GitHub repositories
(nothings/stb, mackron/dr_libs, master branch). No Opus, AAC, WMA, FFmpeg or
GPL/LGPL code is used for music.

## stb_vorbis (MIT)

```
Copyright (c) 2017 Sean Barrett
Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:
The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.
THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## dr_mp3 and dr_flac (MIT No Attribution)

dr_mp3 also contains minimp3 by lieff, dedicated to the public domain (CC0,
<http://creativecommons.org/publicdomain/zero/1.0/>).

```
Copyright 2023 David Reid

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
