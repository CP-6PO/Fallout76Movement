# Fallout 76 Movement

Fallout 76's third-person movement for the player in Fallout 4: eight-way movement with weapons out or away, in and
out of power armor, with 76's animations and speeds.

**No game files are in this repository or in the mod.** A converter makes the animations on your PC from your own
copies of Fallout 76 and Fallout 4. Please don't share its output.

## Requirements

- Fallout 4 1.11.240
- F4SE 0.7.9
- Fallout 76 installed, while converting

## Building

Needs MinGW-w64 for 64-bit Windows.

    cd converter && ./build.sh      # Convert.exe
    cd plugin && ./build.sh         # Fallout76Movement.dll

`converter/build.sh` uses the `-posix` compilers; set `CC` and `CXX` if yours have other names.

## Installing

In a mod folder in Mod Organizer 2, or in `Data`:

| File | Goes in |
|---|---|
| `Fallout76Movement.esp` | the top folder |
| `Fallout76Movement.dll`, `Fallout76Movement.ini` | `F4SE/Plugins` |
| `Convert.exe` | `Tools/Fallout 76 Movement Converter` |

Then run `Convert.exe` with Fallout 4 closed. It finds both games by itself, or asks. Until it has run, the plugin
leaves movement as it is in Fallout 4. See `converter/Read me first.txt` for its options.

## Files

| File | Contents |
|---|---|
| `converter/main.cpp` | The program itself |
| `converter/games` | Finds both games, reads and writes their archives |
| `converter/havok` | Reads 76's animation files, reads and writes Fallout 4's |
| `converter/motion` | Blends the directions, keeps feet planted |
| `converter/graphs` | Adds the new directions to Fallout 4's behaviour graphs |
| `converter/lists` | Updates the game's clip, speed and travel lists |
| `converter/build` | Ties it together; `recipe.h` lists the clips by name |
| `plugin/plugin.cpp` | The F4SE plugin: speeds, turning, camera and jump cost |

## Credits

Code written by [Claude](https://claude.ai) (Anthropic). Idea and direction by darkfire14.

Worked out with the help of the [Fallout 4 decompilation](https://github.com/momusdigital/f4_decomp) project.
Compression by [miniz](https://github.com/richgel999/miniz) (MIT, see `converter/miniz/LICENSE`).
Not affiliated with or endorsed by Bethesda.

## Licence

Open source under the [MIT licence](LICENSE).
