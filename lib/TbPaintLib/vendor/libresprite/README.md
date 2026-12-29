# LibreSprite image core

Image, blending, line drawing, flood fill, palette and mask code from [LibreSprite](https://github.com/LibreSprite/LibreSprite), which inherited it from Aseprite before Aseprite changed its license.

- **Source:** commit `a5a7ca86279fdeb45dd6aa1c71bdc56d8491abf0`, folders `src/doc`, `src/gfx` and `src/base`
- **License:** MIT, see `LICENSE.txt` in each folder. Every file here names the MIT license in its own header.

LibreSprite as a whole is GPLv2 only, which Twite cannot include. Before adding a file, check its own header and everything it includes. `base/with_handle.h`, `base/safe_ptr.h` and `config.h` are GPLv2 only. `fixmath` states no license. Never copy from `app` or `filters`.

## Local changes

- `doc/object.h`: no longer includes `base/with_handle.h` or derives from `WithHandle`, because that file is GPLv2 only.
- `doc/object.cpp`: uses `std::mutex`. The original unlocked its mutex without ever locking it.
- `doc/mask.cpp`: checks `NDEBUG` instead of `_DEBUG`, so its assertions compile on every platform.

The headers in `../support` are ours. They replace `config.h`, `base/config.h` and `base/debug.h`.
