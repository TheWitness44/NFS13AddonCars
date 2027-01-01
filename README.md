# NFS13 Add-on Cars

No more car replacements! This plugin turns them into individual cars without replacing any vehicles. Simply drag and drop a replacer car into the "addons" folder and launch the game.

**Not released yet.** The first public version will be 2.0.0, so expect some rough edges until then.

## What it does

- Converts existing replacer cars into addon cars
- Adds the ability to swap the rims and engine sounds, and to cosmetically tune both addon and vanilla cars.
- Car makers can add bodykits, spoilers, hoods, eight more kinds of parts, Autosculpt zones, engine sounds, paint names and a custom manufacturer (though the intro has to be one that's already in the game.)
- Park an addon car anywhere and press F11 to make a jack spot there.
- Raises the game's memory limits for cars, menus, text and engine sounds, so there's room for up to 186 addon cars and bigger textures.

## Install

You need the PC version of the game on 1.5. Open the zip, select everything and drag it into the game's folder, right next to `NFS13.exe`. That's it.

The [readme](release/NFS13%20Add-on%20Cars%20README.txt) in the download covers the rest, like adding cars, updating, uninstalling, and what to do if something breaks.

The car maker tool zip is optional. You only need it if you want to make cars.

## Make a car

Get the car maker tool zip too, then start with [MAKING_CARS.md](release/addons/MAKING_CARS.md). You'll have your first car in about ten minutes, and after that there's a chapter for everything else you can add to it.

There's also [DAMAGE.md](release/addons/DAMAGE.md) if your car stretches into spikes when it crashes, and [TURBO_SOUNDS.md](release/addons/TURBO_SOUNDS.md) for every turbo and supercharger sound in the game.

## Build

You need Visual Studio 2022 (or just the Build Tools) with "Desktop development with C++", and Python for the second line.

```
build.bat
python -I package.py dist
```

The first line builds the plugin and the command line tool into `build`. The second one packs the two downloads into `dist`. GitHub does the same thing on every push, see [build.yml](.github/workflows/build.yml).

If you want to look around in the code:

- The plugin starts in `src/dllmain.cpp` and the command line tool in `src/cli.cpp`. Both of them use `src/loader.cpp` to find the cars and `src/convert.cpp` to convert them.
- `src/customize.cpp` is the in-game side, so Customize Car and what each car looks like.
- Everything gets patched in memory. `NFS13.exe` itself is never changed, and the plugin checks that it's 1.5 first.

The tests in `tests` need the game installed. Each one tells you how to run it at the top of the file. Some of them use addon cars or a memory dump of the game that we can't upload here, so those won't run for you as is.

## Report a problem

Open an issue and attach `addons\NFS13AddonCars.log`. Just please don't upload any of the game's files.

## Credits

Made by [TheWitness44](https://github.com/TheWitness44) and Claude, an AI by Anthropic.

- [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) by ThirteenAG (MIT). It's the `dinput8.dll` in the download.
- [miniz](https://github.com/richgel999/miniz) (MIT)
- [stb_image](https://github.com/nothings/stb) by Sean Barrett (public domain or MIT)

The code is under the [MIT license](LICENSE). Need for Speed belongs to Electronic Arts, and they have nothing to do with this mod. None of the game's files are in here, and any car you add still belongs to whoever made it.
