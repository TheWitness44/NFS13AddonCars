NFS13 Add-on Cars {VERSION}
for Need for Speed: Most Wanted (2012) on PC

No more car replacements! This turns them into individual cars without replacing any vehicles. Simply drag and drop a
replacer car into the addons folder and launch the game.


INSTALL
1. Close the game and open its folder, the one with NFS13.exe in it. On Steam: right-click the game > Manage > Browse
   local files.
2. Open this zip, select everything (Ctrl+A) and drag it into that folder. If Windows asks, replace the files.
3. Launch the game. The first time, you'll see a small window while it sets up rims and tuning for the 63 vanilla cars.
   That takes about a minute and 0.8 GB of space. It doesn't change any of the game's files.

You need version 1.5 of the game, which is what Steam gives you. Everything else is in the zip. You don't need NFS13Fix
or NFS13Unlimiter, but you can keep them if you already use them.


ADD A CAR
1. Put the car you downloaded into the addons folder. You don't have to unzip it if it's a .zip. If it's a .rar or .7z,
   unpack it into a folder in there.
2. Launch the game. Each car takes a few seconds to set up, or longer if it has bodykits or a custom engine sound. It
   only does that once per car.

The car gets its name from the folder. You'll find it at one of the jack spots of the car it was made to replace, and it
has the same races too. If something doesn't work, you'll get a message that says what and why.

To remove a car, just delete its folder from addons.


WHAT ELSE YOU GET
Go to Customize Car in single player:
- RIMS: swap in rims from 12 of the game's cars, on any car
- TUNING: ride height, camber, track width, wheel size, exhaust note, and the engine sound of any car in the game. Works
  on any car too
- PAINT: if a repair shop repaints your car during a pursuit, it goes back to the one you picked once the cops are gone
- BODYKIT, SPOILER, HOOD, BODY PARTS and Autosculpt sliders, if the addon car was made with them
It's locked during events and pursuits. Every car remembers what you picked.

Want the car parked somewhere else? Park it there and press F11. It'll be there the next time you launch the game.

Want it to drive differently? Every addon car has a stats.ini in its folder where you can change the weight, engine,
gears, brakes and more.

There's more on all of this in addons\README.txt. If you want to make a car yourself, open addons\MAKING_CARS.md.


ONLINE
You can't join public matches in an addon car. You can use them with friends, as long as everybody in the lobby has this
mod and the same car with the same folder name. The rims, parts, tuning and paint you picked are off while you're
online, for you and everybody else. They come back when you leave.


SETTINGS
They're in NFS13AddonCars.ini, which shows up in the game's folder after the first launch. Every setting is explained in
there.


UPDATE
Install the new version right over the old one. You keep your cars, your settings and everything you customized.


UNINSTALL
1. Switch to a vanilla car in the game first. Back up your save too, just in case. It's in
   Documents\Criterion Games\Need For Speed(TM) Most Wanted\Save.
2. Close the game and delete these from its folder:
     addons                (your addon cars are in here, so move them out first if you want to keep them)
     NFS13AddonCars.asi, NFS13AddonCars.exe, NFS13AddonCars.ini
     NFS13 Add-on Cars README.txt
     dinput8.dll and dinput8.ini, but only if no other mod needs them (if there's another .asi file, it does)
If you use NFS13Fix, do this before step 2: take your cars out of addons, set StockCars = 0 in NFS13AddonCars.ini and
launch the game once. That cleans out what this mod put in NFS13Fix's mods folder.


IF SOMETHING GOES WRONG
- No window, no new cars and no NFS13AddonCars.log in the addons folder? Then the mod never started. Make sure
  NFS13AddonCars.asi and dinput8.dll are right next to NFS13.exe and not in a subfolder, and that your antivirus didn't
  delete one of them.
- Missing a car? Open addons\NFS13AddonCars.log. It lists every car and says why one got skipped.
- Missing a new car and you use NFS13Fix? Launch the game one more time.
- If you ask for help, send addons\NFS13AddonCars.log with it.


CREDITS
Made by TheWitness44 and Claude, an AI by Anthropic. It's free and open source (MIT license):
https://github.com/TheWitness44/NFS13AddonCars
Ultimate ASI Loader by ThirteenAG (MIT license) is what loads the mod. That's dinput8.dll.
miniz (MIT license) handles the game's compressed files.
stb_image by Sean Barrett (public domain or MIT license) handles pictures.
All the licenses are in addons\_licenses.
The cars belong to whoever made them, so ask before you share an edited one.
