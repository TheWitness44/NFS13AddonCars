ADD A CAR

1. Drop the car you downloaded in here. A .zip works as is. So does a folder with the car in it, or just the files,
   VEH_<number>_HI.BNDL and VEH_<number>_LO.BNDL (the number is the car it replaces). If it's a .rar or .7z, unpack it
   into a folder in here first.
2. Launch the game. Setting up a new car takes a few seconds, and you won't see anything until that's done. After that
   it's parked at one of the jack spots of the car it would've replaced, and that car is still in the game.

If something doesn't work, addons\NFS13AddonCars.log says what and why. If you have NFS13AddonCars.exe in the game's folder
(the car maker tool, a separate download on GitHub), you also get a window that tells you.

Some things to know about what you drop in:
- A .zip gets turned into a folder with the same name. The zip itself moves to _unpacked, which you can empty whenever.
  If there are any programs in the zip, they don't get unpacked.
- Loose car files get a folder named after the car they replace, like "Audi R8 GT Spyder (add-on)".
- If a folder has two different cars in it, one of them gets moved to a new folder.
- If a folder has a few versions of the same car, only one gets used, and the log says which. Delete the ones you don't
  want, or put each one in a separate folder. Backups of the vanilla files that some mods include get skipped.
- Subfolders are fine. If a mod only has the HI file, that works too. Other racers and faraway cars will just use the
  original car's LO file.
- Console files don't work. Cars for Most Wanted (2005) don't either (those have a GEOMETRY.BIN).
- Folders that start with _ get skipped. _cache and _generated are made by the plugin, so leave those alone.


CHANGE OR REMOVE A CAR

- Name: rename the folder before you play with the car for the first time. After that, set Name in the addon.ini in its
  folder instead (there's one in _example you can copy). If you rename the folder later, the game thinks it's a different
  car, unless addon.ini has a VehicleId.
- How it drives: after the first launch there's a stats.ini in the car's folder. Change the numbers, save, and launch the
  game again. If you mess it up, delete the file and you'll get a fresh one.
- Races: it gets the ones from the car it was made to replace. For a different car's, set Races in its addon.ini to that
  car's number. To see them all, get the car maker tool from GitHub, open a command window in the game's folder and type
  NFS13AddonCars.exe --list-cars
- Where it's parked: drive it there, park it how you want it and press F11. Two rising notes means it saved. One long low
  note means it didn't, and addons\NFS13AddonCars.log says why. The car is there the next time you launch the game, and
  the original car gets its jack spot back. To undo it, delete the [Spot...] lines in the car's addon.ini.
- To remove a car, delete its folder.


ADD RIMS AND ENGINE SOUNDS FOR EVERY CAR

For rims, put a car file that has them in a folder here. Whatever you name the folder is what it's called in the menu:
  addons\_parts\rims\DEEP DISH\VEH_<number>_HI.BNDL
  addons\_parts\rims\DEEP DISH.png                     a picture for the menu (optional)
You can use any car mod for this game, and it only takes the rims from it. Just don't change the number in the file name.

For an engine sound, make a folder for it. If you put a picture in there too, it shows up in the menu:
  addons\_sounds\ROTARY\full_1000-9000.wav
The numbers are the revs the recording starts and ends at. MAKING_CARS.md has everything else you can add to a sound.


CUSTOMIZE CAR

- RIMS get resized to fit the wheel. You keep the car's tires, brake calipers and handling.
- TUNING is only cosmetic, so it won't change how the car drives. The wheels always stay on the ground, but they can clip
  through the fenders if you go too far. You can put any engine sound on any car and it'll match the car's revs. Only the
  car you're driving uses it.
- EXHAUST NOTE: TONE goes from deep and muffled to sharp and raspy. POPS is for the pops and gurgles, TURBO is for the
  whine and blow-offs, and VOLUME is for the engine and exhaust.
- If a bodykit or part has Autosculpt, picking it opens a page of sliders. Right adds 5 %, left takes off 5 %, and you can
  hold either one.
- BACK TO STOCK resets the sliders on that page, and DONE closes it.
- Repair shops still repaint your car during a pursuit, but it goes back to the PAINT you picked once the cops are gone.
  If you don't want that, set RestorePaint = 0 in NFS13AddonCars.ini.
- Everything you pick is saved in addons\looks.ini. Delete a car's lines in there to put it back to stock.


GOOD TO KNOW

- Most cars in the game have three jack spots and an addon car takes one of them, so you can have up to three made from
  the same car. The Most Wanted list cars and the police cars don't have any. An addon car made from one of those
  won't be parked anywhere until somebody gives it a jack spot, which MAKING_CARS.md explains.
- You won't see duplicates of the car you're driving or just got out of. Its jack spots stay empty, unless it's one you
  haven't found yet. If you don't want that, set HideDuplicates = 0 in NFS13AddonCars.ini.
- Online: if somebody doesn't have your addon car, their game would wait for it forever. That's why public matches are
  locked while you're in one, and why you can only pick addon cars in a lobby if everybody there has them with the same
  number (the VehicleId, or just the same folder name). Everybody needs an up to date version of this mod for it. If
  somebody joins without your car, you get switched to a vanilla one.
- Online: everybody with this mod sees your build. If they don't have one of the parts, paints or engine sounds you
  picked, they see or hear the stock one instead.
- You can have up to 186 addon cars. If you go over that, the log says which ones got left out.


MAKE A CAR

It's all in MAKING_CARS.md in this folder. You'll have your first car in about ten minutes, and there's a chapter for
everything else you can add. Open it with Notepad.
