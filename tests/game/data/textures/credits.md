# Texture credits

The terrain textures of the proving ground come from Poly Haven, which
publishes every asset under the CC0 1.0 Universal public domain
dedication (<https://polyhaven.com/license>). CC0 asks for no
attribution, but the source and the authors are recorded here so that
anyone can trace each file.

Each texture is the diffuse map of the asset at the 1K resolution, in
the JPEG download that Poly Haven offers. It was scaled to 512 by 512
pixels and stored as an 8-bit PNG without metadata, because the engine
loads PNG files. The MD5 checksum of each download matched the one that
the Poly Haven API publishes.

| File | Asset | Author | Licence |
|---|---|---|---|
| `grassyGround.png` | Aerial Grass Rock, <https://polyhaven.com/a/aerial_grass_rock> | Rob Tuytel | CC0 1.0 |
| `grayStones.png` | Gray Rocks, <https://polyhaven.com/a/gray_rocks> | Dimitrios Savva | CC0 1.0 |
| `darkRock.png` | Dark Rock, <https://polyhaven.com/a/dark_rock> | Amal Kumar | CC0 1.0 |

The three files take about 1.3 MB together.

## Normal maps

Each material also has the normal map of the same asset, in the OpenGL
convention that Poly Haven names `nor_gl` (green toward the top of the
image), which the highland terrain set names as `normalMap`. They were
downloaded on 15 November 2026 as the 1K JPEG files below, scaled to 512
by 512 pixels with the area filter of FFmpeg 9.0 and stored as 8-bit RGB
PNG files without metadata. The MD5 of each download matched the one that
the Poly Haven API (`https://api.polyhaven.com/files/<asset>`) publishes.

| File | Download | Size | MD5 of the download | SHA-256 of the download |
|---|---|---|---|---|
| `grassyGroundNormal.png` | <https://dl.polyhaven.org/file/ph-assets/Textures/jpg/1k/aerial_grass_rock/aerial_grass_rock_nor_gl_1k.jpg> | 904,956 bytes | `c8aa4c4f09b113cc7edef89ddeaccad9` | `1aa3e23bff453f152e089b9f83aa36b4901651e019f7e2ca01d5331a9bbbda78` |
| `grayStonesNormal.png` | <https://dl.polyhaven.org/file/ph-assets/Textures/jpg/1k/gray_rocks/gray_rocks_nor_gl_1k.jpg> | 1,266,242 bytes | `f29d0ac8ebec48c699e156754e50fbdf` | `1922b18e09a95bb782794163117ea47d62771dd59501085cc95ab10081107a9d` |
| `darkRockNormal.png` | <https://dl.polyhaven.org/file/ph-assets/Textures/jpg/1k/dark_rock/dark_rock_nor_gl_1k.jpg> | 1,006,770 bytes | `ec29e852e783b353c06b630121f5d61c` | `0693d68d1a01b07389c7db22f56f9519ef572135bc2c1e59afbcdb6f52130fcc` |

The stored PNG files have these SHA-256 checksums and take about 1.7 MB
together:

| File | SHA-256 |
|---|---|
| `grassyGroundNormal.png` | `a7863c0f5a2aa0032d2da1dd1e806e4680d52062de73e5370f2acd3a73f97054` |
| `grayStonesNormal.png` | `f270204c58904882d2c1b923602be1d3c6816052008b1a9a6662708868e06dfd` |
| `darkRockNormal.png` | `368ed3f463bfaf033dca530b2554e5862bb87b75d31b16ee759ed0b6fe1cebba` |
