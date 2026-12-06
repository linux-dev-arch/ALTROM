# ALTROM
This is an alternative operating system for the nokia 130 music (MT6261).

## Current Status
* Custom Code execution.
* Bootup from download agent payload or through a custom dual boot bootloader.
* Keypad and Keypad backlights.
* 4MB of internal PSRAM! (cool stuff :D)
* runs completely from ram!.
* Reboot by using watchdog timer reset.
* LCD and a simple graphics driver!
* SD Card Drive and a simple READ ONLY FAT implementation.
* watchdog timer to help with crashes.
* The BATTERY works!
* USB CDC ACM
##  What Does It DO?
* The Payload boots up and shows you the altrom menu interface.
* the left key acts as universal back button.
* press # to put to sleep and press it again to wake it up.
* settings lets you change brightness
* the file manager is navigated by typing the number of the selection and pressing "OK"
* exit file manager by holding "right key" and "OK"
* you can load apps by selecting file and holding right.
* you can execute apps by running "execute app" from the menu.
* DO NOT run "execute app" IF YOU HAVE NOT LOADED AN APP.DOING SO CAN CAUSE THE SYSTEM TO CRASH.

## How to Run?
* You will need a gnu/linux based operating system.
* Download altrom.bin from <a href="https://github.com/linux-dev-arch/ALTROM/releases">releases</a> or build it using <a href=https://github.com/linux-dev-arch/ALTROM#how-to-build-from-source>build instructions</a>.
* Download mediatek-flash tool from <a href="https://github.com/ilyakurdyukov/mediatek_flash">here</a>.
* Copy the Altrom repo to the top folder of the flash tool repo.
* Now if you have a fully supported device go ahead with <a href=https://github.com/linux-dev-arch/ALTROM#altrom-1>ALTROM</a>
* If not the use <a href=https://github.com/linux-dev-arch/ALTROM#altrom-lite> ALTROM LITE</a>
## ALTROM
* For full Altrom you will need an sdcard formated as FAT32.
* Create a folder named  ALTROM in the root of the sdcard.
* Copy the files app_stub.bin and ram_stub.bin to the sdcard inside the ALTROM folder. 
* Poweroff the phone and plug it in while holding the * key or if using dual boot bootloader, hold powerkey and "5".
* run the following command to load Altrom over USB.
```
 make NAME=altrom run
```
* Once it loads, the display lights up and shows a menu.
## ALTROM LITE
* If you have a device with the same soc (MT6261) and LCD does not work , then you can use Altrom Lite.
* It has almost the same features as the full version except it does not support .app and no gui but supports .bin which does not have a gui dependency.
* Suitable for reverse engineering the display.
* You can even toggle  sd card support in the source file.
* To run Altrom Lite run the command.
```
make NAME=altrom_lite run LTO=1
```
* Unplug and replug the device from USB and open the serial monitor.
## How To Build From Source
* Download this Github Repo.
* Note:You must have arm-none-eabi toolchain and clang installed!
* run the following command to build altrom.bin
```
 make NAME=altrom LTO=1
```
* If you wish to build Altrom Lite
```
make NAME=altrom_lite LTO=1
```

## Future Plans
* Get hardware like torch , fm , SIM and VIBR working.

## Supported devices
* Nokia 130 music (TA-1576) [tested]
* Any feature phone with MT6261 chipset <a href=https://github.com/linux-dev-arch/ALTROM#altrom-lite>Altrom lite</a> is recommended due to lack of display panel dependency.

## Credits
* https://github.com/MediatekInfo/DZ09 - Some of the mt6261 reverse engineered
* https://github.com/ilyakurdyukov/mediatek_flash - flash tool and DA loader
* https://github.com/isogashii/fernly/ - Hardware level reverse engineering OS
* <a href="https://drive.google.com/file/d/1_u99xIKyY8CJ5ilEQIDJ67I0Cq0AjG8g/view?usp=sharing">reference datasheet</a> [ALTROM does not redistribute the datasheet.]
