# Font credits

The interface of the proving ground writes its text in two typefaces, and
takes Arabic and Hebrew letters from two fallback typefaces of the Noto
family. All four are published under the SIL Open Font License 1.1. The licence allows the
fonts to be bundled with software, as long as the licence travels with
them, so each family's licence lies beside its file. The fonts are used
unchanged; only the files were renamed to follow the project's rule of
camelCase file names. The Noto files are the static SemiBold instances,
which match the weight of the two main typefaces; `notoOfl.txt` is the
`LICENSE` file at the root of the `fonts` folder of the same commit.

| File | Family and style | Role | Source | Licence |
|---|---|---|---|---|
| `chakraPetchSemiBold.ttf` | Chakra Petch SemiBold, by Cadson Demak | Text: labels, buttons, messages and mission text | `ChakraPetch-SemiBold.ttf` from <https://github.com/google/fonts/tree/main/ofl/chakrapetch> at commit `29b4ec6df2522a8aee279414b78a07910b065874` | OFL 1.1, `chakraPetchOfl.txt` |
| `oxaniumSemiBold.ttf` | Oxanium SemiBold, by Severin Meyer | Headings and numbers: the stock, the power and titles | `fonts/ttf/Oxanium-SemiBold.ttf` from <https://github.com/sevmeyer/oxanium> at commit `a8f39e0c71186190027a093e9001459410192d1e` | OFL 1.1, `oxaniumOfl.txt` |
| `notoSansArabicSemiBold.ttf` | Noto Sans Arabic SemiBold, by the Noto Project Authors | Fallback of both roles for Arabic letters | `fonts/NotoSansArabic/unhinted/ttf/NotoSansArabic-SemiBold.ttf` from <https://github.com/notofonts/notofonts.github.io> at commit `cfa91e36c7240b622fa7fcd3a90eeff15e28ae1c` | OFL 1.1, `notoOfl.txt` |
| `notoSansHebrewSemiBold.ttf` | Noto Sans Hebrew SemiBold, by the Noto Project Authors | Fallback of both roles for Hebrew letters | `fonts/NotoSansHebrew/unhinted/ttf/NotoSansHebrew-SemiBold.ttf` from the same repository and commit | OFL 1.1, `notoOfl.txt` |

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
| `notoSansArabicSemiBold.ttf` | `36482b7e28267a3ea73eb6b86cf697747b5fbe272a9692df739ded695773642a` |
| `notoSansHebrewSemiBold.ttf` | `e6d0059bef465781da0258d9b7631cf63c18963a016be0987e50611a1db4aa90` |
| `notoOfl.txt` | `f2095b08bed08b23a6fe26112fcd679a2bee3f002eef077eb05d215ed1051bd8` |

The fonts belong to the test game rather than to the engine, because the
choice of typeface is part of how a game looks, like its textures and
sprites. A game names its fonts in `game.lua`, so another game can bring
other fonts without any change to the engine.
