# Making cars for NFS13 Add-on Cars

This is for Need for Speed: Most Wanted (2012) on PC. An addon car is just a folder in `addons` with two car files in it, plus whatever extras you feel like adding. The only thing you really need is the HI car file, so start simple and build from there.

1. [Your first car in ten minutes](#1-your-first-car-in-ten-minutes)
2. [Using a different body](#2-using-a-different-body)
3. [addon.ini: name, number, manufacturer and more](#3-addonini)
4. [stats.ini: how it drives](#4-statsini)
5. [Jack spots](#5-jack-spots)
6. [Sound](#6-sound)
7. [Paint names](#7-paint-names)
8. [Rims](#8-rims)
9. [Bodykits](#9-bodykits)
10. [Spoilers, hoods and other parts](#10-spoilers-hoods-and-other-parts)
11. [Autosculpt](#11-autosculpt)
12. [Crash damage](#12-crash-damage)
13. [Before you share it](#13-before-you-share-it)
14. [If something doesn't work](#14-if-something-doesnt-work)

## 1. Your first car in ten minutes

We're going to make a second Audi R8 with a different name, manufacturer, weight, sound and jack spot. You only need the mod and the car maker tool for this.

1. Install Add-on Cars. Then get the car maker tool (`NFS13AddonCars.exe`), which is a separate download on [GitHub](https://github.com/TheWitness44/NFS13AddonCars/releases), and put it in the game's folder too. Now open the game's folder, click the address bar, type `cmd` and press Enter. That's the window you type the commands into.
2. This shows every car in the game and its number:

   ```
   NFS13AddonCars.exe --list-cars
   ```

3. Make a car out of number 122675, the Audi R8 GT Spyder:

   ```
   NFS13AddonCars.exe --new-car "My First Car" --from 122675
   ```

   Now you have `addons\My First Car` with a copy of the Audi's files and an `addon.ini` that explains every setting.
4. Open that `addon.ini` in Notepad. Find these two lines under `[Addon]`, remove the `;` in front of them, change them to this and save:

   ```ini
   [Addon]
   Manufacturer = My Garage
   ManufacturerCountry = Germany
   ```

   If you want a logo for it, put a picture called `logo.png` in the car's folder.
5. Let's give it the turbo from a Porsche 911 Turbo 3.0, which is number 1085186. Remove the `;` in front of `[Sound]` and `Turbo`, then change the number:

   ```ini
   [Sound]
   Turbo = 1085186
   ```

6. Check the car. This does everything the game would do with it, just without having to launch it:

   ```
   NFS13AddonCars.exe --check-car "addons\My First Car"
   ```

   The last line should say `My First Car: works`. If something's wrong, it's listed above that.
7. Launch the game. Your car is parked at the first of the Audi's three jack spots, and the Audi keeps the other two.
8. Drive it somewhere you like, park it and press F11. Two rising notes means it saved the spot.
9. Close the game. There's a `stats.ini` in the car's folder now. Set `MassKg` under `[Body]` to `1200` and save.
10. Launch the game again. The car is parked where you left it, it's 340 kg lighter, and the Audi has all three of its jack spots back.

It still looks like an Audi though, so that's what the next chapter is for.

## 2. Using a different body

The car files work the same as they do for a regular replacer car, so you can make them however you already do. Most people use Blender with DGIorio's addons:

- The [importer](https://burnout.wiki/wiki/Modding/Need_for_Speed_Most_Wanted/NFSMW12_Blender_Importer_addon_tutorial) opens cars from the game
- The [exporter](https://github.com/DGIorio/nfsmw_exporter) saves them again. It works with Blender 3.1 to 3.6, and the page has links to step by step guides for cars

Start from whichever car in the game is closest to yours in size and shape. Your car gets its handling, sounds, races and crash damage until you change them. Don't change the number in the file names, because that's how the mod knows which car yours is based on.

| File | What it is |
|---|---|
| `VEH_<number>_HI.BNDL` | the car you drive |
| `VEH_<number>_LO.BNDL` | the version you see on other racers and from far away. If you don't have one, it uses the original car's |

You don't have to change any IDs. The mod gives your car new ones so it can't clash with the original.

There are three things that are a pain to fix later, so keep them in mind from the start:

- On every wheel, the tire, the rim and the caliper have to be separate models. If they aren't, the rims can't be swapped.
- Anything you want people to be able to swap (a bumper, a hood, a spoiler) has to be a separate model too, see [chapter 10](#10-spoilers-hoods-and-other-parts).
- Leave crash damage for last. It's just [one command](#12-crash-damage).

If you already have car files, give it the HI file. It grabs the LO file too if it's in the same folder:

```
NFS13AddonCars.exe --new-car "My Car" --from "C:\Cars\VEH_122675_HI.BNDL"
```

## 3. addon.ini

All of these lines are optional. `--new-car` makes the file for you, or you can copy the one in `_example`.

```ini
[Addon]
Requires = 1.24.0
Name = My Car
VehicleId = 9122675
JackSpot = 1
Manufacturer = My Garage
ManufacturerCountry = Japan
ManufacturerMovie = Lexus
Races = yes
Callouts = maker
ForcedInduction = turbo
```

| Line | What it does | If you leave it out |
|---|---|---|
| `Requires` | The oldest version of Add-on Cars that your car works with. Anybody on an older one gets told to update, and the car gets skipped. | any version |
| `Name` | What the car is called in the game. | the folder's name |
| `VehicleId` | The car's number. It can be anything up to 16777215 that no other car uses. Saves and online lobbies go by this. | it's made from the folder's name |
| `JackSpot` | Which of the original car's three jack spots to take: 1, 2, 3 or none. It's ignored if the car has a `[Spot1]`. | the first free one |
| `Manufacturer` | One that's already in the game, like Lexus, or a new one. Cars with the same name here share it. | the original car's |
| `ManufacturerCountry` | The country for a new manufacturer: France, Germany, Italy, Japan, Sweden, UK, USA or Russia. | the original manufacturer's |
| `ManufacturerMovie` | Which intro plays for a new manufacturer. It has to be one from the game, since we can't add new ones. | the original manufacturer's |
| `Races` | Which vanilla car's races it gets. Put in that car's number (`--list-cars` shows them), or `no` if you don't want any. Both cars get to do them, so you're not taking them away. | the original car's |
| `Callouts` | What the cops call it. `maker` only uses the manufacturer. `original` uses the original car's lines, which usually say the model. | `maker` |
| `ForcedInduction` | Only for NFS13 Car Performance Mods: `natural`, `turbo`, `supercharger`, or `none` if nothing should fit it (like an electric car). | the original car's |

The logo for a new manufacturer is `logo.png` in the car's folder (JPG, TGA and BMP work too). A transparent background looks best, and it gets resized to 256x128. If you have a few cars from the same manufacturer, only one of them needs it.

If the cops don't have any lines for your manufacturer (Toyota, for example), they use the original car's.

## 4. stats.ini

You get this file in the car's folder the first time you launch the game, already filled in with the car's numbers. Change one, save, and launch the game again. If you delete a line it goes back to what it was, and if you delete the whole file you get a fresh one.

```ini
[Menu]
Horsepower = 560

[Body]
MassKg = 1480
```

- `[Menu]` is only what the menus show. It doesn't change how the car drives.
- `[Body]`, `[Engine]`, `[Drivetrain]` and `[Brakes]` do. Use the real car's numbers to start with, since the vanilla cars mostly do that too.
- Most cars have two gearboxes in here. The one that shifts close to the rev limiter is most likely the one you're driving with. You can't change how many gears there are.
- `[Advanced]` is every other number in the handling. We don't know what most of them do, so change one at a time.

## 5. Jack spots

By default your car takes one of the original car's three jack spots, so you can have up to three addon cars made from the same car. If you give it a custom one, it doesn't take any. If you made yours from a car without jack spots (the police cars and the Most Wanted list cars), you have to give it one or nobody can find it. If that car doesn't have races either, `Races` in [chapter 3](#3-addonini) fixes that.

All you have to do is park it in the game and press F11. Two rising notes means it saved. One long low note means it didn't, and `addons\NFS13AddonCars.log` says why. Every time you press it, it adds a section like this to `addon.ini`. You can write them by hand too:

```ini
[Spot1]
Position = 1544.00, 29.40, 466.00
Heading = 26.7
Pitch = 3
Colour = 2
Place = DOWNTOWN
SwapOtherSide = yes
```

- `Position` is x, height and z, and `Heading` is in degrees. Everything else is optional.
- `Pitch` is how many degrees the nose points up, for when it's on a slope.
- `Colour` is which of the car's paints it's parked in. The numbers are in the log.
- `Place` is the district it shows.
- `SwapOtherSide` is for when the car you get out of ends up in a wall.
- For more spots, use `[Spot2]`, `[Spot3]` and so on. Don't renumber them later, because saves go by that number.
- There's room for 56 new spots, and that's shared between all of your addon cars.

## 6. Sound

### Engine

Make a folder called `sound` in the car's folder and put your recordings in it. The mod turns them into a proper engine sound that follows the revs, same as the vanilla ones. You only need `full`.

| File | What it is | If you leave it out |
|---|---|---|
| `full_1000-7000.wav` | full throttle, one pull from 1000 to 7000 rpm | the original car's sound |
| `full_2500.wav` | full throttle, a loop that stays at 2500 rpm. Add a few at different revs | |
| `full.gin` | full throttle from another Need for Speed. You don't need the revs for these | |
| `part_...` | light throttle, and you can do it any of those three ways | it uses full throttle |
| `off_...` | off the throttle, like `off_7000-1000.wav` | it uses full throttle |
| `idle.wav` | a loop of it idling | it's made from the lowest revs you have |

- The revs in the file name have to match what the recording really starts and ends at.
- The game plays an engine sound and an exhaust sound at the same time. Your file gets used for both, unless you start the name with `engine_` or `exhaust_`, like `exhaust_full_1000-7000.wav`.
- WAVs can be 8, 16, 24 or 32-bit at any sample rate. Stereo gets turned into mono.
- For a pull, use one gear with no shifting, and as little wind and road noise as you can get.

### Turbo, supercharger and blow-off

About half of the cars in the game have these, and yours has whatever the original has. To use a different car's, put in its number:

```ini
[Sound]
Volume = 3
Turbo = 122814
TurboVolume = 0
BlowOff = 1085186
BlowOffVolume = -3
```

`Turbo` gives you the whine, the blow-offs and the turbo lag. `BlowOff` is just the blow-offs. You can set either one to `none` to turn it off. The volumes are in dB, and plain `Volume` is the engine. The game has eight sets of these, and [TURBO_SOUNDS.md](TURBO_SOUNDS.md) shows which cars have which.

If you'd rather use custom ones, put these in the `sound` folder:

| File | What it is |
|---|---|
| `turbo.wav` | a loop of the turbo at full speed. The game makes it lower and quieter as it slows down |
| `supercharger.wav` | a loop of the whine at the rev limiter. It follows the revs, and gets louder with the throttle |
| `blowoff.wav` | letting off the throttle, up to 4 seconds. It's quieter if the turbo wasn't spinning fast |
| `spool.wav` | getting on the throttle |

You can have different blow-offs depending on how fast the turbo was spinning: `blowoff_full.wav` (75 % and up), `blowoff_high.wav` (50 to 75), `blowoff_mid.wav` (25 to 50) and `blowoff_low.wav`. Or number them, `blowoff_1.wav` to `blowoff_8.wav`, and the game picks one of them each time.

None of this changes how much power the car makes. Also, you only hear it on the car you're driving, same as vanilla.

## 7. Paint names

Customize Car shows whatever paints are in the car's files. If it's a paint from the game, it uses the game's name for it. If not, it gets a name based on the color, unless you name it. You can find the numbers in the log or by running `--check-car`.

```ini
[Paint]
1 = CRYSTAL LAUREL SILVER
2 = MIDNIGHT BLUE
```

## 8. Rims

Every car automatically gets the rims from 12 of the game's cars, as long as the wheels are set up like [chapter 2](#2-using-a-different-body) says. If they aren't, the log says "no other rims" and why.

To add custom ones, put a car file that has them in a folder. Whatever you name the folder is what shows in the menu. Keep the number the file came with. You don't need the LO file:

```
addons\My Car\rims\DEEP DISH\VEH_<number>_HI.BNDL
addons\My Car\rims\DEEP DISH.png                       a picture for the menu (optional)
```

They get resized to fit the wheel, and the car keeps its tires, calipers and handling. You can have 31 on a car, not counting the stock ones. If you only want yours to show up:

```ini
[Rims]
Offer = own
```

`own` only shows the ones in the car's folder, `none` gets rid of the page completely, and `all` is the default.

## 9. Bodykits

A bodykit is just another copy of the car's files with a different body, in its folder. Whatever you name the folder is what shows in the menu.

```
addons\My Car\kits\WIDEBODY\VEH_<number>_HI.BNDL
addons\My Car\kits\WIDEBODY\VEH_<number>_LO.BNDL
addons\My Car\kits\WIDEBODY\preview.png                a picture for the menu (optional)
addons\My Car\kits\stock.png                           a picture for the stock body (optional)
```

- Use the same number as the main car files.
- Make the kit from your finished car and only change the body. Anything that's the same gets shared instead of loaded twice, and the log shows how much.
- The handling, sound and paints always come from the main car, no matter what's in the kit's files.
- The pictures get resized to 64x32. A cutout of the car on a transparent background looks best.
- Don't rename a kit's folder once people have it. Anybody using that kit would go back to stock.

## 10. Spoilers, hoods and other parts

These are all inside the car's files, and the game just shows whichever one you picked. That means swapping them doesn't load anything, and you can have up to 32 of each.

1. Make each part a separate model next to the body, in both the HI and the LO file, with everything that only belongs to that part. In Blender a model is an empty, and its name is the ID, like `1A_26_AD_DC`.
2. Take the stock part off the body and make it a model too. If you don't, it pokes through the other ones.
3. List them in `addon.ini`, each one with its ID in the HI file and then the LO file:

```ini
[Spoilers]
STOCK = 1A_26_AD_DC, 03_35_B0_DD
GT WING = E6_05_61_E9, BF_C0_A0_40
NONE =

[Hoods]
STOCK = BA_0F_D5_B2, CF_97_1E_44
VENTED = 39_53_1F_B0, EC_7D_A1_C2

[Roof Scoops]
NONE =
SINGLE = 5C_11_A0_7E, 91_3D_08_C4
```

You can use `[Spoilers]`, `[Hoods]`, `[Front Bumpers]`, `[Rear Bumpers]`, `[Skirts]`, `[Roofs]`, `[Roof Scoops]`, `[Trunks]`, `[Mirrors]` and `[Exhausts]`. You don't have to do all of them. If your car doesn't have one, it just doesn't show in the menu.

- The first line is what the car comes with. If there's only one line, the whole list gets skipped.
- If a line has no IDs, like `NONE =`, it shows nothing there.
- Don't use the same ID for two parts. Any model you don't list always shows.
- For pictures, make a folder named after the section: `spoilers\GT WING.png`, `roof scoops\SINGLE.png` (optional, 64x32).
- If you have bodykits, they need the same models with the same IDs. If one is missing, that kit doesn't get the part, and the log tells you which.
- Don't rename a part once people have it. Anybody using it would go back to the first one.
- Swapping the exhaust doesn't move the flames. They stay where they are in the car file.

## 11. Autosculpt

This is the same idea as Carbon, ProStreet and Undercover. A zone is a shape that you can pull the car towards with a slider, from 0 to 100 %. To make one, you export the car a second time with that zone pulled all the way.

1. Finish the car file first.
2. For each zone, move the points into the full shape and export the car into a separate folder. Only move points. If you add, delete or split any it won't work, and the tool tells you which mesh doesn't match. Do one zone at a time, and do it on every LOD it's on.
3. Make the zone file with this, all on one line:

   ```
   NFS13AddonCars.exe --sculpt VEH_122675_HI.BNDL --zone SPLITTER splitter\VEH_122675_HI.BNDL --zone DIFFUSER diffuser\VEH_122675_HI.BNDL
   ```

   You get a `VEH_122675_HI.sculpt` next to the car file. Leave it there.
4. Do the same thing for the LO file, or it won't show from far away or on other racers. Bodykits need it done for their files too.

If you change the car file after this, you have to make the `.sculpt` file again.

You can also set the order they're in and how far each one starts:

```ini
[Autosculpt]
SPLITTER = 0
DIFFUSER = 50
```

- If a zone moves a part, like a spoiler, it's on that part's page. Everything else is on the bodykit's page.
- Zones with the same name count as one. So if every spoiler has a `WING HEIGHT`, it stays where you set it when you swap spoilers.
- If two zones move the same points, they add up.
- It only changes the shape. Paint, textures, shading, collision and handling all stay the same.

## 12. Crash damage

If parts of your car stretch into long spikes when you crash, the bones aren't set up right. This sets them up like the original car, and it works even if your whole body is one mesh:

```
NFS13AddonCars.exe --wire-damage "addons\My Car"
```

If there's nothing modeled under the panels, losing a bumper leaves a hole. In that case add `--dents-only`. The body keeps its shape and just gets the game's dent and scratch marks:

```
NFS13AddonCars.exe --wire-damage "addons\My Car" --dents-only
```

Run it last, when you're completely done with the mesh. It keeps your old files next to the new ones as `.before_damage`. If you want to switch from one kind to the other, put those back first. You can also check for problems without changing anything:

```
NFS13AddonCars.exe --check-damage VEH_122675_HI.BNDL VEH_122675_LO.BNDL
```

If you want to know how it works or do it by hand, that's all in [DAMAGE.md](DAMAGE.md).

## 13. Before you share it

- [ ] `--check-car` says it works, and you read through its notes.
- [ ] `addon.ini` has a `VehicleId`, and you're never going to change it. That's how saves know which car it is, and how it counts as the same car for everybody online.
- [ ] `Requires` is set to the version of Add-on Cars you made it with.
- [ ] You drove it, crashed it, and looked at it parked and from far away.
- [ ] There's no leftover stuff in the folder, like `.before_damage` files, Blender files or your Autosculpt exports.
- [ ] You're allowed to share everything in it. If you used somebody else's model, sounds or mod, ask them and credit them. Don't upload a plain copy of a vanilla car (like the one from chapter 1), because that's EA's.

Then zip up the car's folder. Use .zip and not .rar or .7z, so people can drop it into `addons` without unpacking it. Add a readme with your name, the credits and a link to Add-on Cars.

## 14. If something doesn't work

- Run `--check-car` first. It tells you what's wrong, and it catches typos in `addon.ini` too.
- `addons\NFS13AddonCars.log` has the same info for every car from the last time you launched the game. It gets cleared on the next launch.
- If a car never finishes loading, its textures might be too big. Vanilla cars use about 7 MB each, and addon cars are often 15 to 30. All the loaded cars share the same memory, which you can raise with `CarGraphicsMB` in `NFS13AddonCars.ini`.
- You can have up to 186 addon cars. The log says so if one got left out because of that.
