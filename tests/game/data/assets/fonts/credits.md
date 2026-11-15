# Font credits

The interface of the proving ground writes its text in two typefaces that
are published under the SIL Open Font License 1.1. The licence allows the
fonts to be bundled with software, as long as the licence travels with
them, so each family's licence lies beside its file. The fonts are used
unchanged; only the files were renamed to follow the project's rule of
camelCase file names.

| File | Family and style | Role | Source | Licence |
|---|---|---|---|---|
| `chakraPetchSemiBold.ttf` | Chakra Petch SemiBold, by Cadson Demak | Text: labels, buttons, messages and mission text | `ChakraPetch-SemiBold.ttf` from <https://github.com/google/fonts/tree/main/ofl/chakrapetch> at commit `29b4ec6df2522a8aee279414b78a07910b065874` | OFL 1.1, `chakraPetchOfl.txt` |
| `oxaniumSemiBold.ttf` | Oxanium SemiBold, by Severin Meyer | Headings and numbers: the stock, the power and titles | `fonts/ttf/Oxanium-SemiBold.ttf` from <https://github.com/sevmeyer/oxanium> at commit `a8f39e0c71186190027a093e9001459410192d1e` | OFL 1.1, `oxaniumOfl.txt` |

Google Fonts publishes Oxanium only as a variable font,
`Oxanium[wght].ttf`, whose default instance is the ExtraLight weight.
stb_truetype, which rasterises the glyphs, always draws a variable font in
its default instance, so the variable file would only ever show the
thinnest weight. The static SemiBold file therefore comes from the
family's own repository, at the commit that the `METADATA.pb` of Google
Fonts names as the source of its files. Its licence text is identical to
the `OFL.txt` that Google Fonts publishes for the family.

| File | SHA-256 |
|---|---|
| `chakraPetchSemiBold.ttf` | `45264de3204ddbd5fb3e14a2402acd5c630d16650ae5fc221d2c52da46a6734b` |
| `oxaniumSemiBold.ttf` | `e2d77ec4ee67b0152166adf5d6393360550a012c2066e0d4589053e14a733cdc` |
| `chakraPetchOfl.txt` | `13831d02389d917d22fcfa6c79f98f8acbf61d230add0e73a4d4dc5f3bfb9e56` |
| `oxaniumOfl.txt` | `fe17c0f2581d71b4e1ea7e636e7f4877c29223e11bb1dd1a871e8c3f2a86336b` |

The fonts belong to the test game rather than to the engine, because the
choice of typeface is part of how a game looks, like its textures and
sprites. A game names its fonts in `game.lua`, so another game can bring
other fonts without any change to the engine.
