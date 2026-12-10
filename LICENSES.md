# Licences and credits

Crumpy's Chess's own code, tools and sound effects are under the MIT licence: see
[LICENSE](LICENSE). It also includes the following third-party work, and each part keeps its own
licence.

## Art: Pixel Art Chess Asset Pack

The board, pieces, rank numbers and file letters come from the **Pixel Art Chess Asset Pack** by
**Ajay Karat | Devil's Work.shop** (<http://devilswork.shop/>), licensed under
[Creative Commons Attribution 4.0 International (CC BY 4.0)](https://creativecommons.org/licenses/by/4.0/).

Files from the pack, in `graphics/`: `board.png`, `board_alt.png`, `bg.png`, `sprites.png`,
`numbers.png`, `text.png`, and `white_*.png` / `black_*.png`.

Changes made (by `tools/convert_assets.py`, which generates the `.bmp` files the game uses):

- The board is redrawn with 20px squares instead of 22px, so it fits the GBA's 160px-high
  screen, and is laid out with a rank-label gutter and a sidebar.
- The pieces, rank numbers and file letters are repacked into GBA sprite sheets (`pieces.bmp`,
  `labels.bmp`) with indexed palettes.
- The cursor and highlight sprites (`marks.bmp`) are new, drawn in the pack's colours.

The pack's own licence and attribution text is in [licenses/pixel-art-chess-asset-pack.md](licenses/pixel-art-chess-asset-pack.md).
This project isn't endorsed by Ajay Karat or Devil's Work.shop.

## Code

| Component | Location | Licence | Copyright |
| --- | --- | --- | --- |
| mcu-max (based on micro-Max 4.8 by H.G. Muller) | `src/mcumax/` | MIT, see [src/mcumax/LICENSE](src/mcumax/LICENSE) | (c) 2022-2025 Gissio |
| MicroChess | `src/microchess/` | MIT, see [src/microchess/LICENSE](src/microchess/LICENSE) | (c) 2023-2026 Trent M. Wyatt |
| Butano (game engine, not included in this repository) | <https://github.com/GValiente/butano> | zlib | (c) 2020-2026 Gustavo Valiente |

Both engines are modified for this game. The changes are listed in [README.md](README.md) and
marked in the source ("Crumpy's Chess" comments in mcu-max).

`include/crumpy_font.h` and `tools/font/common_variable_8x8_font.bmp` are a recoloured copy of
Butano's common 8x8 variable-width sprite font (zlib). A ROM built from this repository also
contains Butano and the libraries it bundles (maxmod, libtonc and others). Their licences are in
the `licenses/` folder of the Butano distribution.

## Sound

The sound effects in `audio/` were created for this game. They are synthesised by
`tools/make_sounds.py` and are under the project's MIT licence.
