# Crash damage on addon cars

This is how Most Wanted (2012) breaks a car, and how to set up yours so it breaks properly instead of stretching into spikes. All of it comes from digging through NFS13.exe 1.5 and checking it against the vanilla cars.

If you just want it to work, skip to [the easy way](#the-easy-way).

## How the game does it

A car takes damage in eight zones: front, rear, left, right, front left, front right, rear left and rear right. The car file (`VEH_<number>_HI.BNDL` and `_LO.BNDL`) has a crash clip for each one (resource type 0xB0). Each clip has 21 poses, one for every 5 % of damage. The game rounds down to the nearest pose, which is why dents show up in steps.

A pose does two things to the bones in the car's skeleton (type 0xB2):

- It moves and turns them a few centimeters. That's your dent.
- It sets their size to 1 or 0. **Size 0 is how a piece comes off.** Everything on that bone shrinks down to a point, and that point gets moved up to 2 meters away.

The dents, creases and scratches on the paint are separate. Those only go by how damaged each zone is and don't use the bones at all. There's a 3 by 5 grid over the car that decides how strong they are in each place.

On top of that, some bones swing around while you drive (the hood, trunk, doors, mirrors and bumpers). Their limits are in the VehicleDamageBehaviour resource, listed by bone name. They pivot around wherever the bone is in the skeleton.

## The one rule

**No point can be on two pieces, and no triangle can connect two pieces.**

Say a point is half on the mirror's bone and half on the door's. When the mirror shrinks down to a point, it drags that point along with it, and that's the long spike you see after a crash. Out of the 182 car files in the game with crash clips, 178 follow this rule perfectly. The other four only break it in a spot or two.

A piece is a bone that comes off, plus every bone under it. Everything else counts as the car itself.

Inside of one piece you can blend as much as you want. That's what makes dents look smooth.

## The easy way

    NFS13AddonCars.exe --wire-damage "<your car's folder>"

It compares your car to the vanilla car it's based on (the one with the number in the file name) and figures out which part of your body is which piece. Then it cuts the meshes where two pieces meet and copies the weights over, one piece at a time. It does every LOD in the HI and LO files, including bodykits in subfolders, and checks the result after. Any weights you already had get replaced. If neither the car nor the tool is in the game's folder, add `--game "<game folder>"`.

- **Your car can be one mesh.** It finds the bumpers, corners, mirrors, windows and lights by where they are and what material they use, and cuts them out if it has to. Nothing moves until you crash.
- **Doors, the hood and the trunk only swing if they're separate**, so not connected to the body's points. If they're connected they just stay on and dent with the body, which is fine. The tool prints a list of which pieces it found.
- It needs the vanilla car's skeleton and vertex layouts. You have those if you exported your meshes into its files.
- Start from a vanilla car with a similar shape. If it's really different, the cuts will still be clean, but they might be in weird places.
- Your old files stay next to the new ones as `.before_damage`. Rename them back if you want to undo it. If you have Autosculpt, the `.sculpt` files get updated too. Run this last, when you're completely done with the mesh.

### If there's nothing under the panels

Vanilla cars have a crash beam, a radiator and light housings behind the bumpers. Cars from older games usually don't have anything there, so you'd lose a bumper and see a hole. For those, add `--dents-only`:

    NFS13AddonCars.exe --wire-damage "<your car's folder>" --dents-only

The body keeps its shape. Nothing comes off, nothing bends, and the doors and hood don't swing. You still get damage though, because the game draws the dents, creases and scratches on the paint wherever you got hit. It doesn't change your meshes or the vanilla car.

For those marks to look right, your paint has to use one of the `VehicleNFS13_BodyPaint` shaders, and the second and third UV maps have to be laid out like the vanilla car's. The second one is for dents, and the third is for scratches and dirt. Copy them over panel by panel, with the seams in the panel gaps. If you just copy the first UV map, you'll get zigzags or no marks at all.

To switch from one kind to the other, put the `.before_damage` files back first.

Everything past this point is for doing it by hand, or for changing what the tool made.

## The pieces of the Mercedes-Benz SLS AMG

Every car's list is a bit different. The check at the bottom of this page tells you which bones are the problem on yours.

| Bone | What's on it | Comes off at |
|---|---|---|
| 0 | the shell, headlight and taillight housings | never |
| 1 to 5 | hood | never |
| 6 to 8 | trunk lid | never |
| 10 to 13 | fenders over the wheels, blended with 0 | never |
| 14 | rear window | rear 40 % |
| 16, 17 / 20, 21 | left / right door | never |
| 18 / 22 | left / right mirror | left / right 25 % |
| 19 / 23 | left / right door window | left / right 40 % |
| 24, 25 | front bumper | front 100 % |
| 26 / 27 | front bumper's left / right corner | front left / front right 60 % |
| 28 | grille insert | front 10 % |
| 29, 30 | rear bumper | rear 100 % |
| 32 / 31 | rear bumper's left / right corner | rear left / rear right 60 % |
| 33, 34 | rear bumper's lower pieces | rear 10 %, 35 % |
| 35 | headlight glass | front 25 % |
| 36 / 37 | left / right taillight glass | rear left / rear right 25 % |

## Doing the weights by hand

1. Match each part of your car to one piece of the vanilla car you started from. Mirrors, windows, light glass and the grille go 100 % on their one bone.
2. For the doors, hood, trunk, shell and bumpers, copy the weights from the closest point on the vanilla car, but only from that piece's bones. If you copy from the whole car it goes wrong, because the closest point to a door's edge is often on the mirror, the window or the fender.
3. If your bumper is one mesh and the vanilla one has separate corners, cut yours where the closest vanilla piece changes. Split the points along the cut so the two sides don't share any. Keep the normals, or you'll see the cut before you even crash.
4. Do all of that for every LOD and for the LO file. If you decimate a mesh after weighting it, copy the weights again, since decimating averages the bone numbers of the points it merges.
5. If your mirrors aren't in the same place as the vanilla car's, move their bones too. Otherwise they shake around the wrong point.

## Checking it

    NFS13AddonCars.exe --check-damage VEH_122773_HI.BNDL VEH_122773_LO.BNDL

This lists every place where two pieces are still connected, with the bones and where it is on the car (in meters left, up and forward from the middle). If it says `comes apart cleanly`, you're good.
