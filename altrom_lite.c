#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "defines.h"
#include "watchdog.c"
#include "divmod.c"
#include "init_hw.c"
#include "gpt.c"
#include "usb_driver.c"
#include "helpers.c"
#include "other_helpers.c"
#define SD_NO_TEST
#define FAT_NO_UI

#define SD_SUPPORT //enable sd support
#define WDT
#ifdef SD_SUPPORT
#include "sd.c"
#include "fat.c"
#include "fs.c"
#endif

#include "battery.c"
#include "bat.c"
#include "rtc.h"
#include "rtc.c"
#include "audio.c"
#include "altrom_shell.c"

void entry_main(){
	init();
        watchdog_init(5);
        PMU_SetPWRKEYLongPressFunction(1,1);
        timer_init();
        battery_init();
        if(KP_ZERO!=0){
                Force_Battery_Power_Hold();
        }
	audio_init();
	RTC_Initialize();
	usb_init();
	delay_ms(100);
	/*for(;;){
		uart_print("HEllo");
		usb_poll();
		watchdog_feed();
		if(KP_LEFT==0){
			watchdog_reset();
		}
	}*/
#ifdef SD_SUPPORT
	if(fs_init()!=0){
		kp_blink(1000,30);
	}
	//if(!fat_mount()){
	//	kp_blink(100,30);
	//}
#endif
	altrom_shell_run();
}
