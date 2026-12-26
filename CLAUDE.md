@AGENTS.md

For manual SNES oracle runs, download the relevant fixture from the
[SNES oracle save library](https://github.com/zdiemer/chrono-trigger-reimplemented/tree/main/oracle/movies/saves)
when available. Keep downloads under `build/oracle/`, record their source
revision, and replay them against the local USA SNES ROM to verify behavior.
The `.ctm` files are controller input movies. When a movie names an `.srm`
file under the repository's `oracle/saves/`, download that file from the same
revision and check its CRC against the movie header before booting the oracle.
