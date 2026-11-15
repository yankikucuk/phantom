# Fuzzing

The files in this folder feed arbitrary bytes to the readers of outside
data, which must refuse what they cannot read without crashing or reading
out of bounds:

| Target | Reader |
|---|---|
| `netMessage` | The messages of multiplayer games, `netDecode` |
| `netBeacon` | The beacons of games on the local network, `netBeaconDecode` |
| `command` | One encoded command, `commandDecode` |
| `replay` | Replay files, `replayReaderOpen` and the reading of every tick |
| `saveFile` | The container of saved games, `saveFileRead` |
| `worldState` | A world's saved state, `worldRestore`, into a fresh world of the crossing, which then runs a tick |
| `mapTerrain` | The cells of a map package, `terrain.bin`, packed into a `.phx` with the crossing's description |

The Lua files of a game, its definitions, maps and scripts, are not
fuzzed here: they run in the sandbox of `docs/decisions/luaScripting.md`,
whose limits their own tests check.

`fuzzTargets.c` holds the targets and makes their seeds: those of the
replay, the saved game and the world's state from a short game of two
computer opponents on the crossing, the others from messages, a beacon,
a command and the crossing's cells written directly. Two drivers run them:

- `tests/fuzzSmokeTest.c` runs every target over its seeds and 1500
  mutations of them on every build, so a reader that breaks fails the
  tests at once; the sanitize preset also catches reads out of bounds. It
  writes the seeds to `build/<preset>/tests/fuzzCorpus/<target>`.
- `libFuzzerMain.c` becomes one libFuzzer program per target in the
  `fuzz` preset, which needs LLVM's clang from Homebrew:

```sh
cmake --preset fuzz
cmake --build --preset fuzz
ctest --preset default -R fuzzSmokeTest          # writes the seed corpus
mkdir -p corpus scratch && cp build/default/tests/fuzzCorpus/replay/* corpus/
PHANTOM_FUZZ_SCRATCH=scratch build/fuzz/fuzz/fuzzReplay corpus -max_total_time=600
```

The programs are `fuzzNetMessage`, `fuzzNetBeacon`, `fuzzCommand`, `fuzzReplay`,
`fuzzSaveFile`, `fuzzWorldState` and `fuzzMapTerrain`. Readers that take
a file get the bytes through a scratch file in `PHANTOM_FUZZ_SCRATCH`, so
each running program needs a folder of its own. A minute of each found
nothing when the targets were written; `worldState` is the slowest,
because it builds a whole world for every input.
