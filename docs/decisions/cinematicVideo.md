# Cinematic video

## Decision

Cinematic videos are stored as WebM files that contain AV1 pictures and
Opus sound. They are decoded with three libraries that are written in C
and published under the BSD licence: nestegg reads the WebM container,
dav1d decodes the pictures and libopus decodes the sound. All three
formats are free of patent licensing, and the same decoding code runs on
macOS, Windows and Linux, so we do not depend on the decoders of each
operating system.

Videos are produced in 1080p, and 4K is optional. The dav1d decoder
handles both resolutions on the processor.

Subtitles are kept in a separate text file for each language. A video
therefore never has to be encoded again when it is translated.

The decoded pictures are uploaded to the graphics card as textures. This
allows a video to play full screen as a cut-scene, and it also allows a
video to play inside the game, for example in a briefing or as a
portrait.

Transparent video is not needed for now. AV1 inside WebM supports
transparency only poorly, so if we need transparent videos later, we
will add VP9 with an alpha channel for those videos alone.
(The tenth milestone made transparent AV1 videos instead, with the
opacity carried as WebM carries the alpha of VP9;
`tenthMilestoneVideo.md`, item 7, says why.)

## Alternatives we rejected

H.264 requires patent licensing. Its free decoder from Cisco only
handles some of the profiles, and the decoders of the operating systems
would have meant a separate code path on every platform. VP9 is free of
patents, but it compresses less efficiently than AV1. Bink 2 requires a
commercial licence, and the quality of Theora is far behind the others.

## Consequences

Encoding AV1 takes a long time, but it only happens once, when the
videos are made.
