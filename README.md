# FruitStats

<img src="icon.png" width="96" alt="FruitStats icon">

A PS5 system monitor on GTA VI's phone, as a [FruitBasket](https://github.com/hadobedo/FruitBasket) app. It only reads: it changes no setting and stops no payload.

![FruitStats on the phone in GTA VI: temperatures, fan, load, game memory and power](screenshot.jpg)

- **Now:** CPU and chip temperature, fan, CPU load, game memory, graphics and CPU power.
- **History:** temperatures and fan over the last 10 minutes or hour. It starts over when the app restarts.
- **Running:** every payload, its memory and how long it has run. FruitBasket apps show their names.
- **System:** °C or °F, an optional heat alert (off by default), free space, uptime and firmware.

Needs FruitBasket 0.2.9 or later. Checked on firmware 13.60 only; a reading another firmware lacks shows "--".

## Install

With GTA VI closed, send `install-fruitstats.elf` from the [latest release](https://github.com/rigid94/FruitStats/releases/latest) to the console's ELF loader (port 9021).

## What the numbers are

- **Fan** is how hard the fan is driven, 0 to 100 %. The PS5 gives no speed in RPM.
- **Power** is two of the chip's supplies as the PS5 reports them. It is not the console's draw at the wall, and no one has checked it with a meter. A third supply reads a steady 85 W with the console idle, so there is no total.
- **Game memory** is what the game has reserved. A game takes nearly all of its memory at the start and shares it out itself, so the figure hardly moves, and how much of it is really in use can't be read from outside. There is no figure for the system's memory: the PS5 doesn't give a reliable one.
- **Unnamed payload:** payloads sent to the ELF loader all have the same name. FruitStats works out which ones are FruitBasket apps from the code each app leaves as it starts and the order in FruitBasket's log. What doesn't fit stays unnamed. A wrong name is possible only if something else starts a payload in the same second or two as the apps and one of those apps has stopped since.

Off the phone it reads the temperatures and the fan every 10 seconds, for the history and the alert.

## Build

In WSL or Linux with the PS5 payload SDK and FruitBasket 0.3.3 beside this folder: `sh wsl-build.sh test release check`. The installer is `build/install-fruitstats.elf`. `tools/preview.sh` draws the pages on the PC.

`probe/` has two one-shot payloads that show what the PS5 answers; `probe/results/` has what they found about game memory.

## Credits

The calls were worked out in public by [ps5-payload-dev/sdk](https://github.com/ps5-payload-dev/sdk), [ps5-exporter](https://github.com/Marice/ps5-exporter), [ps5-heatline](https://github.com/JunMoXiaoQiu/ps5-heatline), [ps5-hwinfo](https://github.com/drakmor/ps5-hwinfo) and [ps5upload](https://github.com/phantomptr/ps5upload). The code here is our own. GPL-3.0, see LICENSE.
