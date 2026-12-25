#include <stdint.h>
#include "defines.h"
#include "watchdog.c"
//#include "divmod.c"
#include "init_hw.c"
//#include "gpt.c"
//#include "usb_driver.c"
#include "helpers.c"
#define SD_NO_TEST
#define FAT_NO_UI
#include "sd.c"
#include "fat.c"
//#include "divmod.c"
//#include "battery.c"
//#include "gpt.c"
#define APP_ENTRY 0x70000000

int load_file(const char *path, uint32_t address)
{
    fat_file_t file;

    if (fat_open(&file, path) != FAT_OK)
        return -1;

    uint32_t size = file.size;

    if (size == 0)
        return -2;

    int bytes = fat_read(&file, (void *)address, size);

    if (bytes != (int)size)
        return -3;

    return (int)size;
}

void entry_main(char *path){
	sd_init();
	fat_mount();
	int size = load_file(path, APP_ENTRY);
	if (size > 0) {
		watchdog_disable();
    		void (*app_entry)(void) = (void (*)(void))APP_ENTRY;
    		app_entry();
		//jump(0x70000000);
	}
	else{
		for(;;){
		}
	}
}
