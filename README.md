# emoji-pick-me

A dmenu-style emoji picker for Wayland, drawn as a paper scroll from a 1997 video game: the sheet hangs in front of you and curls back into a roll at the top and at the bottom.

Launch it, type a query, pick an emoji with the arrow keys or the mouse, press Enter: the emoji is copied to the clipboard and the scroll rolls up.

Written in plain C without any toolkit: the program talks to the compositor over the Wayland protocol directly and draws everything itself with OpenGL ES 2, PS1-style: low resolution, wobbling vertices, "swimming" textures, 15-bit colour with dithering, scanlines.

## Features

- **Search in any language.** Names and keywords of 1923 emoji in 54 languages (all [CLDR](https://cldr.unicode.org/) languages written in Latin or Cyrillic) are built into the program, nothing is downloaded, and a query finds them in any of these languages at once: `огонь`, `fire`, `feu` and `:fire:` all give 🔥 whatever your interface language is. Matches in English and in the language of names come first. Several words work as AND; case and diacritics do not matter (`ёлка` = `елка`, `zolw` finds `żółw`)
- **Recently used emoji** come first (can be turned off and limited)
- **Keyboard and mouse:** hover, click, drag the paper, the wheel, click the rolls to turn a page. The list shows each emoji's name and, below it, its shortcode (or the English name)
- **Overlay above all windows** in the middle of the screen with the keyboard grabbed (wlr-layer-shell, like dmenu/fuzzel); closes on `Esc`, after a pick, or on a click next to the scroll
- **One small executable**, needs only the libraries every Wayland desktop has; no emoji font, no `wl-copy`, no `curl`

## Controls

| Keys | Action |
|---|---|
| typing text | search |
| `↑` / `↓`, `Ctrl+P` / `Ctrl+N` | select an emoji |
| `PgUp` / `PgDn`, `Home` / `End` | jump by a page / to the ends |
| `Backspace`, `Ctrl+W`, `Ctrl+U` | erase a character / a word / everything |
| `Enter` or click | copy the emoji and close |
| `Ctrl+,` | settings (and back) |
| `Esc` | close (in settings — back) |

Shortcuts work in any keyboard layout: `Ctrl+,` is the same key in the Russian layout (`Ctrl+б`).

## Settings

`Ctrl+,` winds the scroll to the settings page. Changes apply at once and are saved.

- **Language of names** — which language the names in the list are shown in: `auto` (from `$LANG`) or any of the 54 languages. It does not limit the search. The interface itself is in Russian or English, following `$LANG`
- **Show recent** — yes / no
- **Remember at most** — 1–200 recent emoji (`Shift+←/→` steps by 10)
- **Forget recent**

`↑`/`↓` choose a line, `←`/`→` change it, `Enter` toggles. With the mouse, a click on the left half of the paper decreases a value and on the right half increases it.

Files:

- `~/.config/emoji-pick-me/config` — `recent_enabled`, `recent_max`, `language`
- `~/.local/share/emoji-pick-me/recent` — recent emoji, one per line

(`$XDG_CONFIG_HOME` and `$XDG_DATA_HOME` are respected.)

Command line:

```sh
emoji-pick-me                      # open the picker
emoji-pick-me --lang de            # show names in German for this run
emoji-pick-me --list-langs         # list the 54 languages
emoji-pick-me --shot out.png --lang ru --query огонь   # render a frame without a window
```

## Download

Every [release](https://github.com/qobrito/EmojiPickMe/releases) has a ready executable for x86_64 Linux. It needs glibc ≥ 2.34 (Ubuntu 22.04, Debian 12, Fedora 35 and newer) and a Wayland compositor:

```sh
chmod +x emoji-pick-me-*-x86_64
install -Dm755 emoji-pick-me-*-x86_64 ~/.local/bin/emoji-pick-me
```

## Building

Dependencies — a C compiler, `make`, `pkg-config`, `wayland-scanner` and the development files of libwayland, libEGL, libGLESv2, libxkbcommon and zlib:

```sh
# Arch Linux
sudo pacman -S --needed base-devel wayland libglvnd libxkbcommon zlib
# Debian / Ubuntu
sudo apt install build-essential pkg-config libwayland-dev libxkbcommon-dev libegl-dev libgles-dev zlib1g-dev
```

```sh
git clone https://github.com/qobrito/EmojiPickMe.git
cd EmojiPickMe
make
make install        # into ~/.local/bin; PREFIX=/usr/local make install for elsewhere
```

### Release build

`./packaging/build-release.sh` builds the release executable in an Ubuntu 22.04 Docker container (so that it runs on older systems too) and puts it into `dist/emoji-pick-me-<version>-x86_64`. Needs Docker with a running daemon.

### Data

`data/emoji.dat` (4 MiB, embedded into the executable at build time) and `src/charmap.h` are generated and committed, so a normal build needs no network. To update them (new emoji, new CLDR):

```sh
make data           # = python3 tools/gen-data.py data
```

This needs Python 3 with Pillow built with raqm, Noto Color Emoji (`/usr/share/fonts/noto/NotoColorEmoji.ttf`, or pass another path) and internet access; downloads are cached in `build/gen-cache/`. A language is included only if the pixel font can write its names; after adding glyphs to `src/font.c`, run `python3 tools/gen-data.py charmap` (and `make data` to pick up new languages).

## How it works

| File | What it does |
|---|---|
| `src/plat.c` | Wayland without a toolkit: layer-shell overlay (xdg-shell fallback), EGL, keyboard via xkbcommon with compose and key repeat, pointer and cursor, the clipboard, signals; one `poll` loop |
| `src/scene.c` | the 3D scroll built from primitives every frame — the sheet, the two rolls behind it that the paper curls back into, spiral roll ends, a shadow; stepped pixel-art lighting — and the PS1 filter (vertex snapping, affine textures, 15-bit colour with Bayer dithering, scanlines, colour fringe, grain) |
| `src/app.c` | what is written on the paper (drawn by the CPU into a texture), keyboard and mouse, animations, settings |
| `src/font.c` | the 5×7 pixel font with Latin and Cyrillic, drawn by hand; letters with diacritics are composed from a letter and a mark (`src/charmap.h`) |
| `src/data.c`, `src/blob.c` | the embedded data (`.incbin`): emoji, names in every language, the ready search text of all languages, pictures |
| `src/search.c` | search and ranking |
| `src/config.c` | settings and recent emoji, written atomically |
| `src/offscreen.c`, `src/png.c` | `--shot`: rendering without a window into a PNG |
| `tools/gen-data.py`, `tools/gendata.py` | the data generator |
| `protocol/` | Wayland protocol XML (xdg-shell, wlr-layer-shell) |

At rest the sheet faces the camera so that one pixel of the paper is exactly one pixel of the low-resolution frame: the text stays crisp, and only movement makes it swim.

Wayland clipboards belong to the program that offers the data, so after a pick the window closes and the process stays in the background serving paste requests until something else is copied (like `wl-copy` does).

## Configuring niri

Add to `~/.config/niri/config.kdl`:

```kdl
binds {
    Mod+Period { spawn "emoji-pick-me"; }
}
```

A `window-rule` is not needed: the picker is a layer-shell surface (namespace `emoji-pick-me`), not a regular window. It can be styled via `layer-rule { match namespace="emoji-pick-me" ... }`.

## Troubleshooting

- **Opens as a regular window instead of an overlay** — the compositor does not support wlr-layer-shell, so the program falls back to xdg-shell.
- **`cannot initialize EGL` / `no suitable EGL config`** — no working OpenGL ES 2 driver (Mesa or the GPU vendor's).
- **A letter shows as `?`** — the pixel font has no glyph for it yet.

## Credits

- Emoji list: [Unicode emoji-test.txt](https://unicode.org/Public/emoji/latest/emoji-test.txt) — Unicode License v3
- Names and keywords: [Unicode CLDR](https://github.com/unicode-org/cldr) — Unicode License v3
- Shortcodes: [github/gemoji](https://github.com/github/gemoji) — MIT
- Emoji pictures: reduced to pixel art from [Noto Color Emoji](https://github.com/googlefonts/noto-emoji) — SIL Open Font License 1.1
- Protocols: xdg-shell (MIT), wlr-layer-shell (© 2017 Drew DeVault, see `protocol/`)
