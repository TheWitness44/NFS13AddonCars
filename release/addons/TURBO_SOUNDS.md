# Turbo and supercharger sounds in Need for Speed Most Wanted (2012)

This is every turbo and supercharger sound in the game and which cars use them, straight from the PC version's car files (1.5).

There are 73 cars with full car files. 35 of them have a turbo or supercharger sound, but there are only 8 different sets between them.

## Using a set

Put this in your car's `addon.ini`:

```ini
[Sound]
Turbo = 2076524
BlowOff = 1085186
```

- `Turbo` gives you the whole set: the whine, blow-offs, spool-up and turbo lag.
- `BlowOff` only gives you the blow-offs, and it can be from a different set.
- Both of them need a **car number**, not a record or recording ID. Cars in the same set sound the same, so it doesn't matter which one you pick.
- Set either one to `none` to turn it off.

## The sets

| Set | Record ID | Cars | Number to use | Kind | Blow-offs | Spool-up | Number of cars |
|---|---|---|---|---|---|---|---|
| 1 | `0xD677C` | Skyline, Impreza, Evo X | `2076524` | turbo | all 4 | no | 9 |
| 2 | `0x17F712` | MP4-12C, GT-R, Agera R | `589261` | turbo | all 4, but the ones below half speed are almost silent | no | 7 |
| 3 | `0x17F61D` | 911 GT2, BMW 1M, Bentley | `1085698` | turbo | all 4 | no | 6 |
| 4 | `0x1D1995` | Huayra, Marussia B2 | `1551590` | turbo | all 4 | no | 2 |
| 5 | `0x209075` | Veyron Vitesse, Venom GT | `2076005` | turbo | all 4 | no | 2 |
| 6 | `0x1D19D8` | Veyron Super Sport | `122692` | turbo | all 4, but the ones below half speed are almost silent | no | 1 |
| 7 | `0x19CEB4` | 911 Turbo 3.0 | `1085186` | turbo | all 4, but the ones below half speed are almost silent | yes | 1 |
| 8 | `0xE8EA1` | Corvette ZR1, SLS, Ford GT | `621053` | supercharger | 2 of 4: none below half turbo speed | no | 7 |

If you're only after blow-offs, go with set 1, 3, 4 or 5, since those work at any turbo speed. Sets 2, 6 and 7 are almost silent below half speed, and set 8 has nothing there.

Some of them are pretty similar:

- Sets 4 and 5 have the same blow-offs. The whine in set 5 is just higher pitched.
- Sets 2, 6 and 7 use the same blow-off recordings. Set 6 plays them slower and deeper.

## Cars and sounds in each set

How to read these tables:

- The game picks a blow-off based on how fast the turbo was spinning when you let off. If a row has a few recordings, it plays one of them each time.
- A volume of 1.00 plays the recording as is.
- Pitch works the same way, so 0.70 is slower and deeper. If it's a range, it goes from the lowest turbo speed (or revs) in that row to the highest. Nothing in the files calls this value pitch, we worked that out from how the game uses it.
- If a whine has more than one row, those are layered on top of each other for different speeds.

### Set 1: `0xD677C`, turbo

Use any of these numbers:

| Number for addon.ini | Car |
|---|---|
| `1160139` | Audi A1 clubsport quattro |
| `2196131` | Audi RS3 Sportback |
| `2196197` | Ford Fiesta ST |
| `1160480` | Ford Focus RS500 |
| `1399539` | Ford Focus ST |
| `1097100` | Lancia Delta HF Integrale |
| `866832` | Mitsubishi EVOLUTION X |
| `2076524` | NISSAN SKYLINE GT-R (R34) |
| `122814` | Subaru Cosworth Impreza |

| Sound | Plays when | Sequence | Volume | Pitch | Recordings |
|---|---|---|---|---|---|
| Whine | turbo speed 0 to 60 % | `0xD677D` | 0.40 | 0.99 to 1.20 | `0xD6785` (0.36 s) |
| Whine | turbo speed 23 to 100 % | `0xD677D` | 1.50 | 0.82 to 1.07 | `0xD6784` (0.89 s) |
| Whine | turbo speed 0 to 60 % | `0xD677D` | 0.50 | 0.89 to 1.00 | `0xD6786` (0.92 s) |
| Whine | turbo speed 30 to 100 % | `0xD677D` | 0.50 | 0.98 to 1.22 | `0xD6787` (0.86 s) |
| Blow-off | turbo at 75 % or more | `0xD67A2` | 4.00 | 1.00 | `0xD4DE9` (1.79 s), `0xD4DE7` (2.57 s) |
| Blow-off | turbo at 50 to 75 % | `0xD67A3` | 3.00 | 1.00 | `0xD6798` (2.34 s), `0xD4DE8` (1.71 s) |
| Blow-off | turbo at 25 to 50 % | `0xD67A4` | 2.50 | 1.00 | `0xD6792` (0.62 s), `0xD4DE6` (1.09 s), `0xD4DE5` (0.74 s) |
| Blow-off | turbo below 25 % | `0xD4DEB` | 0.50 | 1.00 | `0xD6792` (0.62 s), `0xD4DE4` (0.86 s) |

Turbo lag: gains 0.20 of the gap per frame at full speed and 0.05 at rest, loses 0.07 and 0.02.

### Set 2: `0x17F712`, turbo

Use any of these numbers:

| Number for addon.ini | Car |
|---|---|
| `589261` | Koenigsegg Agera R |
| `122765` | McLaren MP4-12C |
| `122769` | Mercedes-Benz SL 65 AMG |
| `1467179` | Mercedes-Benz SL 65 AMG |
| `435169` | NISSAN GT-R EGOIST |
| `1085830` | Porsche 918 Spyder Concept |
| `535621` | Porsche Panamera Turbo S |

| Sound | Plays when | Sequence | Volume | Pitch | Recordings |
|---|---|---|---|---|---|
| Whine | turbo speed 2 to 60 % | `0x17F718` | 1.00 | 0.89 to 1.00 | `0x17F711` (1.00 s) |
| Whine | turbo speed 30 to 100 % | `0x17F718` | 1.00 | 0.98 to 1.22 | `0x17F70F` (1.00 s) |
| Whine | turbo speed 2 to 60 % | `0x17F718` | 1.00 | 0.81 to 1.16 | `0xF3458` (1.50 s) |
| Whine | turbo speed 30 to 100 % | `0x17F718` | 0.70 | 1.00 | `0xF345D` (0.92 s) |
| Blow-off | turbo at 75 % or more | `0x17F713` | 1.00 | 1.00 | `0x17F732` (1.02 s), `0x17F72C` (1.48 s), `0x17F730` (1.73 s) |
| Blow-off | turbo at 75 % or more | `0x17F713` | 1.00 | 1.00 | `0x17F733` (1.30 s), `0x17F72D` (0.89 s), `0x17F731` (1.17 s) |
| Blow-off | turbo at 50 to 75 % | `0x17F714` | 1.00 | 1.00 | `0x17F73C` (1.64 s), `0x17F738` (1.52 s) |
| Blow-off | turbo at 50 to 75 % | `0x17F714` | 1.00 | 1.00 | `0x17F73D` (1.38 s), `0x17F739` (1.68 s) |
| Blow-off | turbo at 25 to 50 % | `0x17F715` | 0.05 | 1.00 | `0x17F736` (1.36 s), `0x17F734` (1.38 s) |
| Blow-off | turbo at 25 to 50 % | `0x17F715` | 0.05 | 1.00 | `0x17F737` (1.42 s), `0x17F735` (1.22 s) |
| Blow-off | turbo below 25 % | `0x17F715` | 0.05 | 1.00 | `0x17F736` (1.36 s), `0x17F734` (1.38 s) |
| Blow-off | turbo below 25 % | `0x17F715` | 0.05 | 1.00 | `0x17F737` (1.42 s), `0x17F735` (1.22 s) |

Turbo lag: gains 0.20 of the gap per frame at full speed and 0.05 at rest, loses 0.07 and 0.02.

### Set 3: `0x17F61D`, turbo

Use any of these numbers:

| Number for addon.ini | Car |
|---|---|
| `1085698` | Alfa Romeo 4C Concept |
| `2196263` | Alfa Romeo Mito QV |
| `866774` | Bentley Supersports ISR |
| `2196065` | BMW 1 Series M Coupe |
| `2076399` | Porsche 911 GT2 |
| `1085958` | Range Rover Evoque |

| Sound | Plays when | Sequence | Volume | Pitch | Recordings |
|---|---|---|---|---|---|
| Whine | turbo speed 0 to 60 % | `0x17F630` | 1.00 | 0.89 to 1.00 | `0x17F618` (1.00 s) |
| Whine | turbo speed 30 to 100 % | `0x17F630` | 1.00 | 0.98 to 1.22 | `0x17F619` (1.00 s) |
| Blow-off | turbo at 75 % or more | `0x17F61E` | 1.50 | 1.00 | `0x17F617` (3.00 s), `0x17F615` (3.00 s), `0x17F612` (3.00 s) |
| Blow-off | turbo at 50 to 75 % | `0x17F61F` | 1.25 | 1.00 | `0x17F60E` (3.00 s), `0x17F610` (3.00 s), `0x17F616` (3.00 s) |
| Blow-off | turbo at 25 to 50 % | `0x17F620` | 1.00 | 1.00 | `0x17F60D` (2.00 s), `0x17F611` (2.00 s), `0x17F60F` (2.00 s) |
| Blow-off | turbo below 25 % | `0x17F620` | 1.00 | 1.00 | `0x17F60D` (2.00 s), `0x17F611` (2.00 s), `0x17F60F` (2.00 s) |

Turbo lag: gains 0.20 of the gap per frame at full speed and 0.05 at rest, loses 0.07 and 0.02.

### Set 4: `0x1D1995`, turbo

Use any of these numbers:

| Number for addon.ini | Car |
|---|---|
| `1551590` | Marussia B2 |
| `535435` | Pagani Huayra |

| Sound | Plays when | Sequence | Volume | Pitch | Recordings |
|---|---|---|---|---|---|
| Whine | turbo speed 2 to 60 % | `0x1D198F` | 1.00 | 0.89 to 1.00 | `0x17F729` (1.00 s) |
| Whine | turbo speed 30 to 100 % | `0x1D198F` | 1.50 | 0.98 to 1.22 | `0x17F727` (1.00 s) |
| Whine | turbo speed 2 to 60 % | `0x1D198F` | 1.00 | 0.81 to 1.16 | `0xF3458` (1.50 s) |
| Whine | turbo speed 30 to 100 % | `0x1D198F` | 0.70 | 1.00 | `0xF345D` (0.92 s) |
| Blow-off | turbo at 75 % or more | `0x1D1990` | 3.00 | 1.00 | `0x17F732` (1.02 s), `0x17F72C` (1.48 s), `0x17F730` (1.73 s) |
| Blow-off | turbo at 50 to 75 % | `0x1D1991` | 2.00 | 1.00 | `0x17F73C` (1.64 s), `0x17F738` (1.52 s) |
| Blow-off | turbo at 25 to 50 % | `0x1D1992` | 1.00 | 1.00 | `0x17F736` (1.36 s), `0x17F734` (1.38 s) |
| Blow-off | turbo below 25 % | `0x1D1992` | 1.00 | 1.00 | `0x17F736` (1.36 s), `0x17F734` (1.38 s) |

Turbo lag: gains 0.20 of the gap per frame at full speed and 0.05 at rest, loses 0.07 and 0.02.

### Set 5: `0x209075`, turbo

Use any of these numbers:

| Number for addon.ini | Car |
|---|---|
| `2076005` | Bugatti Veyron Vitesse |
| `2076137` | Hennessey Venom GT Spyder |

| Sound | Plays when | Sequence | Volume | Pitch | Recordings |
|---|---|---|---|---|---|
| Whine | turbo speed 2 to 60 % | `0x209076` | 1.00 | 1.89 to 2.00 | `0x17F729` (1.00 s) |
| Whine | turbo speed 30 to 100 % | `0x209076` | 1.50 | 1.98 to 2.22 | `0x17F727` (1.00 s) |
| Whine | turbo speed 2 to 60 % | `0x209076` | 1.00 | 1.81 to 2.16 | `0xF3458` (1.50 s) |
| Whine | turbo speed 30 to 100 % | `0x209076` | 0.70 | 1.50 | `0xF345D` (0.92 s) |
| Blow-off | turbo at 75 % or more | `0x1D1990` | 3.00 | 1.00 | `0x17F732` (1.02 s), `0x17F72C` (1.48 s), `0x17F730` (1.73 s) |
| Blow-off | turbo at 50 to 75 % | `0x1D1991` | 2.00 | 1.00 | `0x17F73C` (1.64 s), `0x17F738` (1.52 s) |
| Blow-off | turbo at 25 to 50 % | `0x1D1992` | 1.00 | 1.00 | `0x17F736` (1.36 s), `0x17F734` (1.38 s) |
| Blow-off | turbo below 25 % | `0x1D1992` | 1.00 | 1.00 | `0x17F736` (1.36 s), `0x17F734` (1.38 s) |

Turbo lag: gains 0.20 of the gap per frame at full speed and 0.05 at rest, loses 0.07 and 0.02.

### Set 6: `0x1D19D8`, turbo

Use any of these numbers:

| Number for addon.ini | Car |
|---|---|
| `122692` | Bugatti Veyron Super Sport |

| Sound | Plays when | Sequence | Volume | Pitch | Recordings |
|---|---|---|---|---|---|
| Whine | turbo speed 2 to 60 % | `0x1D19D4` | 0.80 | 0.89 to 1.00 | `0x17F618` (1.00 s) |
| Whine | turbo speed 30 to 100 % | `0x1D19D4` | 1.30 | 0.98 to 1.22 | `0x17F619` (1.00 s) |
| Whine | turbo speed 2 to 60 % | `0x1D19D4` | 0.50 | 0.81 to 1.16 | `0xF3458` (1.50 s) |
| Whine | turbo speed 30 to 100 % | `0x1D19D4` | 0.50 | 1.00 | `0xF345D` (0.92 s) |
| Blow-off | turbo at 75 % or more | `0x1D19EB` | 1.00 | 0.70 | `0x17F732` (1.02 s), `0x17F72C` (1.48 s), `0x17F730` (1.73 s) |
| Blow-off | turbo at 75 % or more | `0x1D19EB` | 1.00 | 0.70 | `0x17F733` (1.30 s), `0x17F72D` (0.89 s), `0x17F731` (1.17 s) |
| Blow-off | turbo at 50 to 75 % | `0x1D19EC` | 1.00 | 0.70 | `0x17F73C` (1.64 s), `0x17F738` (1.52 s) |
| Blow-off | turbo at 50 to 75 % | `0x1D19EC` | 1.00 | 0.70 | `0x17F73D` (1.38 s), `0x17F739` (1.68 s) |
| Blow-off | turbo at 25 to 50 % | `0x1D19ED` | 0.05 | 0.70 | `0x17F736` (1.36 s), `0x17F734` (1.38 s) |
| Blow-off | turbo at 25 to 50 % | `0x1D19ED` | 0.05 | 0.70 | `0x17F737` (1.42 s), `0x17F735` (1.22 s) |
| Blow-off | turbo below 25 % | `0x1D19ED` | 0.05 | 0.70 | `0x17F736` (1.36 s), `0x17F734` (1.38 s) |
| Blow-off | turbo below 25 % | `0x1D19ED` | 0.05 | 0.70 | `0x17F737` (1.42 s), `0x17F735` (1.22 s) |

Turbo lag: gains 0.20 of the gap per frame at full speed and 0.05 at rest, loses 0.07 and 0.02.

### Set 7: `0x19CEB4`, turbo, with spool-up

Use any of these numbers:

| Number for addon.ini | Car |
|---|---|
| `1085186` | Porsche 911 Turbo 3.0 |

| Sound | Plays when | Sequence | Volume | Pitch | Recordings |
|---|---|---|---|---|---|
| Whine | turbo speed 2 to 60 % | `0x19CEBA` | 1.00 | 0.89 to 1.00 | `0x17F711` (1.00 s) |
| Whine | turbo speed 30 to 100 % | `0x19CEBA` | 1.00 | 0.98 to 1.22 | `0x17F70F` (1.00 s) |
| Whine | turbo speed 2 to 60 % | `0x19CEBA` | 1.00 | 0.81 to 1.16 | `0xF3458` (1.50 s) |
| Whine | turbo speed 30 to 100 % | `0x19CEBA` | 0.70 | 1.00 | `0xF345D` (0.92 s) |
| Blow-off | turbo at 75 % or more | `0x19CEB5` | 1.00 | 1.00 | `0x17F732` (1.02 s), `0x17F72C` (1.48 s), `0x17F730` (1.73 s) |
| Blow-off | turbo at 75 % or more | `0x19CEB5` | 1.00 | 1.00 | `0x17F733` (1.30 s), `0x17F72D` (0.89 s), `0x17F731` (1.17 s) |
| Blow-off | turbo at 50 to 75 % | `0x19CEB6` | 1.00 | 1.00 | `0x17F73C` (1.64 s), `0x17F738` (1.52 s) |
| Blow-off | turbo at 50 to 75 % | `0x19CEB6` | 1.00 | 1.00 | `0x17F73D` (1.38 s), `0x17F739` (1.68 s) |
| Blow-off | turbo at 25 to 50 % | `0x19CEB7` | 0.05 | 1.00 | `0x17F736` (1.36 s), `0x17F734` (1.38 s) |
| Blow-off | turbo below 25 % | `0x19CEB7` | 0.05 | 1.00 | `0x17F736` (1.36 s), `0x17F734` (1.38 s) |
| Spool-up | turbo above half speed | `0x19CEB8` | 1.00 | 1.00 | `0x17F61A` (0.30 s) |
| Spool-up | turbo at half speed or less | `0x19CEB9` | 0.70 | 1.00 | `0x17F61B` (0.30 s) |

Turbo lag: gains 0.20 of the gap per frame at full speed and 0.05 at rest, loses 0.07 and 0.02.

### Set 8: `0xE8EA1`, supercharger

Use any of these numbers:

| Number for addon.ini | Car |
|---|---|
| `621053` | Chevrolet Camaro ZL1 |
| `122701` | Chevrolet Corvette ZR1 |
| `122699` | Corvette Z06 Police Pursuit |
| `2196466` | Dodge Charger R/T |
| `122714` | Ford GT |
| `1399602` | Jaguar XKR |
| `122773` | Mercedes-Benz SLS AMG |

| Sound | Plays when | Sequence | Volume | Pitch | Recordings |
|---|---|---|---|---|---|
| Whine | engine revs 0 to 100 % | `0xE8E92` | 1.00 | 0.25 to 1.20 | `0x237A4A` (1.00 s) |
| Blow-off | turbo at 75 % or more | `0x237A4E` | 4.00 | 1.00 | `0x237A51` (0.57 s), `0x237A52` (0.47 s) |
| Blow-off | turbo at 50 to 75 % | `0x237A4E` | 4.00 | 1.00 | `0x237A51` (0.57 s), `0x237A52` (0.47 s) |

Turbo lag: none, it follows the engine instantly.

## Recordings

These are all mono EALayer3, and a lot of them get reused between sets.

| Recording | Length | Stored in | Used by |
|---|---|---|---|
| `0xD4DE4` | 0.86 s | the car files | set 1 (blow-off) |
| `0xD4DE5` | 0.74 s | the car files | set 1 (blow-off) |
| `0xD4DE6` | 1.09 s | the car files | set 1 (blow-off) |
| `0xD4DE7` | 2.57 s | `VEHICLES\WAVES.BNDL` | set 1 (blow-off) |
| `0xD4DE8` | 1.71 s | the car files | set 1 (blow-off) |
| `0xD4DE9` | 1.79 s | the car files | set 1 (blow-off) |
| `0xD6784` | 0.89 s | the car files | set 1 (whine) |
| `0xD6785` | 0.36 s | the car files | set 1 (whine) |
| `0xD6786` | 0.92 s | the car files | set 1 (whine) |
| `0xD6787` | 0.86 s | `VEHICLES\WAVES.BNDL` | set 1 (whine) |
| `0xD6792` | 0.62 s | the car files | set 1 (blow-off) |
| `0xD6798` | 2.34 s | the car files | set 1 (blow-off) |
| `0xF3458` | 1.50 s | the car files | set 2 (whine), set 4 (whine), set 5 (whine), set 6 (whine), set 7 (whine) |
| `0xF345D` | 0.92 s | the car files | set 2 (whine), set 4 (whine), set 5 (whine), set 6 (whine), set 7 (whine) |
| `0x17F60D` | 2.00 s | the car files | set 3 (blow-off) |
| `0x17F60E` | 3.00 s | the car files | set 3 (blow-off) |
| `0x17F60F` | 2.00 s | the car files | set 3 (blow-off) |
| `0x17F610` | 3.00 s | the car files | set 3 (blow-off) |
| `0x17F611` | 2.00 s | the car files | set 3 (blow-off) |
| `0x17F612` | 3.00 s | the car files | set 3 (blow-off) |
| `0x17F615` | 3.00 s | the car files | set 3 (blow-off) |
| `0x17F616` | 3.00 s | the car files | set 3 (blow-off) |
| `0x17F617` | 3.00 s | the car files | set 3 (blow-off) |
| `0x17F618` | 1.00 s | the car files | set 3 (whine), set 6 (whine) |
| `0x17F619` | 1.00 s | the car files | set 3 (whine), set 6 (whine) |
| `0x17F61A` | 0.30 s | the car files | set 7 (spool-up) |
| `0x17F61B` | 0.30 s | the car files | set 7 (spool-up) |
| `0x17F70F` | 1.00 s | the car files | set 2 (whine), set 7 (whine) |
| `0x17F711` | 1.00 s | the car files | set 2 (whine), set 7 (whine) |
| `0x17F727` | 1.00 s | the car files | set 4 (whine), set 5 (whine) |
| `0x17F729` | 1.00 s | the car files | set 4 (whine), set 5 (whine) |
| `0x17F72C` | 1.48 s | the car files | set 2 (blow-off), set 4 (blow-off), set 5 (blow-off), set 6 (blow-off), set 7 (blow-off) |
| `0x17F72D` | 0.89 s | the car files | set 2 (blow-off), set 6 (blow-off), set 7 (blow-off) |
| `0x17F730` | 1.73 s | the car files | set 2 (blow-off), set 4 (blow-off), set 5 (blow-off), set 6 (blow-off), set 7 (blow-off) |
| `0x17F731` | 1.17 s | the car files | set 2 (blow-off), set 6 (blow-off), set 7 (blow-off) |
| `0x17F732` | 1.02 s | the car files | set 2 (blow-off), set 4 (blow-off), set 5 (blow-off), set 6 (blow-off), set 7 (blow-off) |
| `0x17F733` | 1.30 s | the car files | set 2 (blow-off), set 6 (blow-off), set 7 (blow-off) |
| `0x17F734` | 1.38 s | the car files | set 2 (blow-off), set 4 (blow-off), set 5 (blow-off), set 6 (blow-off), set 7 (blow-off) |
| `0x17F735` | 1.22 s | the car files | set 2 (blow-off), set 6 (blow-off) |
| `0x17F736` | 1.36 s | the car files | set 2 (blow-off), set 4 (blow-off), set 5 (blow-off), set 6 (blow-off), set 7 (blow-off) |
| `0x17F737` | 1.42 s | the car files | set 2 (blow-off), set 6 (blow-off) |
| `0x17F738` | 1.52 s | the car files | set 2 (blow-off), set 4 (blow-off), set 5 (blow-off), set 6 (blow-off), set 7 (blow-off) |
| `0x17F739` | 1.68 s | the car files | set 2 (blow-off), set 6 (blow-off), set 7 (blow-off) |
| `0x17F73C` | 1.64 s | the car files | set 2 (blow-off), set 4 (blow-off), set 5 (blow-off), set 6 (blow-off), set 7 (blow-off) |
| `0x17F73D` | 1.38 s | the car files | set 2 (blow-off), set 6 (blow-off), set 7 (blow-off) |
| `0x237A4A` | 1.00 s | the car files | set 8 (whine) |
| `0x237A51` | 0.57 s | the car files | set 8 (blow-off) |
| `0x237A52` | 0.47 s | the car files | set 8 (blow-off) |

## Cars with no turbo or supercharger sound

You can't use these for `Turbo` or `BlowOff`:

- `1160082` Ariel Atom 500 V8
- `2196529` Aston Martin DB5
- `2196595` Aston Martin DBS
- `122672` Aston Martin V12 Vantage
- `122675` Audi R8 GT Spyder
- `1160025` BAC Mono
- `122682` BMW M3 Coupé
- `393276` BMW M3 GTR
- `393001` Caterham Superlight R500
- `1467156` Caterham Superlight R500
- `122704` Dodge Challenger SRT8
- `122706` Dodge Charger SRT8
- `1399322` Dodge Charger SRT8
- `300097` Ford F-150 SVT Raptor
- `1467164` Ford F-150 SVT Raptor
- `122716` Ford Mustang Boss 302
- `122713` Ford Police Interceptor
- `510072` Ford Police Interceptor
- `392074` Lamborghini Aventador
- `2076203` Lamborghini Aventador J
- `1085091` Lamborghini Countach
- `2076339` Lamborghini Diablo SV
- `1085633` Lamborghini Gallardo
- `1085511` Lexus LFA
- `122757` Maserati GT MC Stradale
- `1467172` Maserati GT MC Stradale
- `2076070` McLaren F1 LM
- `2076462` NISSAN 350Z
- `2076266` Pagani Zonda R
- `2196399` Pontiac Firebird T/A
- `1085007` Porsche 911 Carrera S
- `1467186` Porsche 911 Carrera S
- `2196000` Porsche 918 Spyder
- `1467242` S.W.A.T Van
- `1085576` Shelby COBRA 427 
- `2196334` Shelby GT500™
- `1160350` SRT Viper GTS
- `1085764` Tesla Roadster Sport

## If you want to edit the files directly

- The IDs above are the low half of the game's resource IDs. The high half is `0x01000000`, so record `0xD677C` is `0x01000000000D677C`.
- A car's sound data is the type `0x207` resource named by the CRC-32 of `<car number>_vehiclesound` in `VEH_<car number>_HI.BNDL`. The import at `+0x58` points to the record. If that import isn't there, the car doesn't have any of these sounds.
- In the record: blow-offs at `+0x0C`, spool-ups at `+0x2C`, the list of whines at `+0x40` (how many: `+0x54`), turbo lag at `+0x44`.
