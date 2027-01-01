// what the first launch writes to NFS13AddonCars.ini
R"ini(; Settings for NFS13 Add-on Cars. You don't have to change any of this. If you mess something up, delete this file and
; launch the game, and you'll get a fresh one.
[AddonCars]
; 1 = the cars in the addons folder show up in the game, 0 = turns the mod off
Enabled = 1

; the folder you drop cars into, inside the game's folder
Folder = addons

; auto     = uses NFS13Fix's mods folder if you have NFS13Fix, otherwise redirect
; nfs13fix = always uses NFS13Fix's mods folder
; redirect = doesn't use NFS13Fix, and gives the game the cars directly when it reads its files
Mode = auto

; 1 = sets up every car again each time you launch the game. It's slow, so only use it if something's broken
AlwaysRebuild = 0

; 1 = shows a small window while cars get set up, and a message if one doesn't work, 0 = only writes it to the log.
; The window only works if NFS13AddonCars.exe (the car maker tool, a separate download) is in the game's folder
Window = 1

; 1 = vanilla cars get rims, tuning and paint in Customize Car too, 0 = only addon cars do
StockCars = 1

; 1 = you won't see duplicates of the car you're driving or just got out of (unless you haven't found that one yet)
; 0 = same as vanilla, so there can be one parked right next to you
HideDuplicates = 1

; 1 = if a repair shop repaints your car during a pursuit, it goes back to the paint you picked once the cops are gone
; 0 = same as vanilla, so you keep the repair shop's paint
RestorePaint = 1

[Rims]
; 1 = you can use the rims from 12 of the game's cars, 0 = only the ones you add (see addons\README.txt)
GameRims = 1

[Sounds]
; 1 = you can use the engine sounds from the game's cars, 0 = only from addon cars and the ones you add
; (see addons\README.txt)
GameSounds = 1

[Spots]
; The key that makes a jack spot where you're parked (see addons\README.txt). It's a Windows key code, so 122 = F11,
; and 0 = off
Key = 122

[Memory]
; You shouldn't have to touch these unless a car never finishes loading.
; This is the game's memory for cars, in MB (vanilla: 32 for graphics, 5 for main). It was made for vanilla cars, which are
; about 7 MB each, but addon cars are often 15 to 30. If the textures don't fit, the car never finishes loading.
; It only gets raised if you have addon cars or StockCars is 1. 0 = vanilla (main has plenty to spare).
CarGraphicsMB = 128
CarMainMB = 0
; The same thing for the game's rules and menu logic (vanilla: 3 MB) and its text (vanilla: 1 MB). Those are almost full
; already and every addon car adds to them. If one runs out, the game crashes when you load into the world.
RulesMB = 8
TextMB = 2
; How many resources the rules files can have in total (vanilla: 1100, and the game already uses 1083)
RulesResources = 2000
; The same thing for the menu's pages and pictures (vanilla: 3 MB and 2560 resources). Bodykits, parts and paints use these.
; If you have NFS13Unlimiter, that handles it instead
MenuMB = 6
MenuResources = 5120
; And for engine sounds (vanilla: 34 MB). There are one or two extra loaded when you swap your engine sound
CarSoundMB = 44
)ini"
