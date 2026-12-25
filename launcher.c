#define MENU_COUNT 7
//#define UI_BG       0x10A2
//#define UI_TEXT     0xEF1E
//#define UI_ACCENT   0xB5BC
static volatile uint32_t ticks100;
bool KP_BL_TOGGLE=false;
static void gpt1_isr(void)                /* the handler: no arguments, no return value */
{
        (void)GPT_STA;                        /* clear the timer's own flag */
        usb_poll();
}


void sysinfo(void){
	while(KP_LEFT){
		fb_clear(UI_BG);
		draw_string8(10,10,"BATTERY:",UI_TEXT,UI_BG,0,0);
		uint32_t mv  = battery_read_mv();
	        int per = battery_percent(mv);
        	int chg = charger_connected();
		draw_int8(85,10,per,UI_TEXT,UI_BG);
		draw_string8(10,25,"CHARGING:",UI_TEXT,UI_BG,0,0);
		if(chg){draw_string8(89,25,"YES",UI_TEXT,UI_BG,0,0);}
		if(!chg){draw_string8(89,25,"NO",UI_TEXT,UI_BG,0,0);}
		draw_string8(10,40,"VOLTAGE:",UI_TEXT,UI_BG,0,0);
		draw_int8(89,40,mv,UI_TEXT,UI_BG);
		draw_string8(125,40,"mv",UI_TEXT,UI_BG,0,0);
		draw_string8(10,55,"torch:",UI_TEXT,UI_BG,0,0);
		if(torch_get()){
			draw_string8(70,55,"ON",UI_TEXT,UI_BG,0,0);
		}
		else{
			draw_string8(70,55,"OFF",UI_TEXT,UI_BG,0,0);
		}
		fb_flush();
		watchdog_feed();
	}
}


void about_altrom(void){
	fb_clear(UI_BG);
	draw_string8(40,10,"Welcome to ALTROM!",UI_TEXT,UI_BG,0,5);
	draw_string8(40,30,"an open source os ",UI_TEXT,UI_BG,0,5);
	draw_string8(70,50,"written by",UI_TEXT,UI_BG,0,5);
	draw_string8(75,70,"linuxdev",UI_TEXT,UI_BG,0,5);
	draw_string8(40,90," for Phones with",UI_TEXT,UI_BG,0,5);
	draw_string8(35,110,"the MT6261 chipset",UI_TEXT,UI_BG,0,5);
	draw_string8(10,150,__DATE__" "__TIME__,UI_TEXT,UI_BG,1,2);
	draw_string8(10,180,"PRESS left key TO GO BACK",UI_TEXT,UI_BG,0,5);
	fb_flush();
	for(;;){
		watchdog_feed();
		if(!KP_LEFT){
			break;
		}
	}
}
static const char *menu_items[MENU_COUNT] = {
    "File Manager",
    "Calculator",
    "Settings",
    "Execute App",
    "Sysinfo",
    "About ALTROM",
    "Poweroff"
};

void poweroff(void){
	fb_clear(UI_BG);
	draw_string12(10, 10,"Powering off...",UI_TEXT,UI_BG,0,0);
	fb_flush();
	Release_Battery_Power_Hold();
	for(;;){}
}

void (*app[])(void) = {
    file_mgr,
    calc,
    brightness_change,
    exec_app,
    sysinfo,
    about_altrom,
    poweroff
};
static void draw_menu_item(int sel,int selected){
	//draw_bmp(menu_icons[sel],10,(40*sel)+10,16,16);
	draw_string12(20,(40*sel)+23+20,menu_items[sel],UI_TEXT,UI_BG,0,0);
	if(selected){
		fb_round_rect_outline(5,(40*sel)+10+20,230,40,8,UI_ACCENT);
	}
}

static void draw_menu(int sel){
	fb_clear(UI_BG);
	draw_string12(75,10,"ALTROM",UI_BG,UI_TEXT,0,5);
	RTC_DATETIME dt = RTC_GetDateTime();
	draw_int8(180, 10, dt.Time.Hour, UI_TEXT, COL_BLACK);
	draw_int8(205, 10, dt.Time.Min, UI_TEXT, COL_BLACK);
	//draw_int8(60, 50, dt.Time.Sec, COL_WHITE, COL_BLACK);
	for(int i=0;i<MENU_COUNT;i++){
		if(sel==i){
			draw_menu_item(i,1);
		}
		else{
			draw_menu_item(i,0);
		}
	}
}

void launcher(void){
	sd_init();
	fat_mount();
	fb_clear(UI_BG);
	int selected=0;
	irq_init();
	GPT1_CON = 0; GPT1_PS = 0; GPT1_DAT = 16384 / 100;
       irq_attach(IRQ_GPT, gpt1_isr, 0);     /* 2. register (0 = edge); this unmasks the source */
       GPT1_CON = GPT_REPEAT | GPT_EN;       /* 3. start the peripheral */
       irq_enable();
	for(;;){
		//GPT1_CON = 0; GPT1_PS = 0; GPT1_DAT = 16384 / 100;
        	//irq_attach(IRQ_GPT, gpt1_isr, 0);     /* 2. register (0 = edge); this unmasks the source */
        	//GPT1_CON = GPT_REPEAT | GPT_EN;       /* 3. start the peripheral */
        	//irq_enable();
		int chg = charger_connected();
		if(chg)
			charger_start();
		if(!chg)
			charger_stop();
		watchdog_feed();
		draw_menu(selected);
		if(!KP_CENTER_UP&&selected>0){
			selected--;
		}
		if(!KP_STAR){
			torch_toggle();
			delay_ms(100);
		}
		if(!KP_CENTER_DOWN&&selected<(MENU_COUNT-1)){
			selected++;
		}
		if(!KP_OK){
			app[selected]();
		}
		if(pwrkey_pressed()){
			delay_ms(150);
			backlight_off();
			KP_BL=0;
			for(;;){
				delay_ms(100);
				watchdog_feed();
				if(pwrkey_pressed()){
					KP_BL=3;
					backlight(4);
					delay_ms(200);
					break;
				}
			}
		}
		fb_flush();
	}
}
