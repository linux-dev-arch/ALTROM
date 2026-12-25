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
#include "lcd.c"
#include "fb.c"
#include "fonts.c"
#include "font.h"
#include "tests.c"
#include "sd.c"
#include "fat.c"
#include "battery.c"
#include "irq.c"
#include "settings.c"
#include "apps.c"
#include "bat.c"
#include "menu.c"
#include "rtc.h"
#include "rtc.c"
#include "audio.c"
#include "bitmap.c"
#include "torch.c"
#include "launcher.c"
void load_ram_stub(void){
	sd_init();
	fat_mount();
	int size1= load_file("/ALTROM/ram_stub.bin",0x003D8200);
	int size2= load_file("/ALTROM/app_stub.bin",0x003D6200);
	if(size1<0||size2<0){
		fb_clear(COL_BLACK);
		audio_tone(22,7,100);
		draw_string8(10,120,"Failed to load stub",COL_RED,COL_BLACK,0,0);
		fb_flush();
		delay_ms(500);
	}
}
//include "rtc_test.c"
//#include "flash.c"
//#include "flash_test.c"


//#include "power.c"
//#include "power_debug.c"
void entry_main(void){
        int brightness=4;
        init();
	watchdog_init(5);
	PMU_SetPWRKEYLongPressFunction(1,1);
	timer_init();
        lcd_init();
	//lcd_dma_init();
	sd_init();
	torch_init();
	battery_init();
        backlight(brightness);
	if(KP_ZERO!=0){
		Force_Battery_Power_Hold();
	}
	audio_init();
	fb_clear(COL_BLACK);
	//psram_test();
	fb_flush();
	load_ram_stub();
	//file_mgr();
	RTC_Initialize();
	//rtc_test();
	usb_init();
	if(!KP_RIGHT){
		//debug logging mode
		uart_print("Booted Altrom!\r\nLoading Menu\r\n");
		draw_string12(10,160,"USB LOGS ENABLED",COL_GREEN,COL_BLACK,0,0);
		fb_flush();
		wait_poll();
	}
	//draw_bmp("/ALTROM/ICONS/GPU.BMP", 10, 20, 60,60);
	fb_flush();
	launcher();
	//menu();
}
