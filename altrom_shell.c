
#define SHELL_INPUT_SIZE 128
#define MAX_ARGS 8

static char input[SHELL_INPUT_SIZE];
static int input_len = 0;
static int input_overflow = 0;
static int skip_lf = 0;

/* -------------------------------------------------- */
/* Output                                               */
/* -------------------------------------------------- */

static void shell_write(const char *s)
{
    uart_print(s);
}

/* -------------------------------------------------- */
/* String helpers                                       */
/* -------------------------------------------------- */

static int parse_args(char *args, char *argv[])
{
    int argc = 0;

    while (*args && argc < MAX_ARGS) {
        while (*args == ' ' || *args == '\t')
            args++;

        if (!*args)
            break;

        argv[argc++] = args;

        while (*args && *args != ' ' && *args != '\t')
            args++;

        if (*args)
            *args++ = '\0';
    }

    return argc;
}

static int str_equal(const char *a, const char *b)
{
    while (*a && *b) {
        if (*a != *b)
            return 0;
        a++;
        b++;
    }

    return *a == *b;
}

static char *skip_spaces(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;

    return s;
}

/* -------------------------------------------------- */
/* Commands                                             */
/* -------------------------------------------------- */
#ifdef SD_SUPPORT
static void shell_ls_entry(const fat_ent_t *entry)
{
    shell_write(entry->name);

    if (entry->attr & FS_ATTR_DIRECTORY)
        shell_write("/");

    shell_write("\r\n");
}
/*
static void shell_load_entry(const char *filename,uint32_t address) {
    char path[FS_MAX_PATH];
    fs_make_path(path, fs_cwd, filename);
    fs_load_file(path,address);
}
*/

int load_file(const char *path, uint32_t address)
{
    fat_file_t file;

    if (fat_open(&file, path) != FAT_OK)
        return -1;

    uint32_t size = file.size;

    int bytes = fat_read(&file, (void *)address, size);

    if (bytes != (int)size)
        return -2;

    return size;
}

#endif
static void shell_help(void)
{
    shell_write("\r\nAvailable commands:\r\n");
    shell_write("  help       Show this help\r\n");
    shell_write("  echo       Print text\r\n");
    shell_write("  clear      Clear terminal\r\n");
    shell_write("  kp_led     Toggle the Keypad LED\r\n");
    shell_write("  peek       Peek a memory address\r\n");
    shell_write("  poke       Write a byte to memory\r\n");
    shell_write("  ls         List current dir\r\n");
    shell_write("  cd         Change Dir\r\n");
    shell_write("  pwd        Print current working directory\r\n");
    shell_write("  load       Loads a file into an address\r\n");
    shell_write("  jump       Jumps to the given address\r\n");
    shell_write("  wdt        Toggle Watchdog Timer");
    shell_write("  poweroff   Power off the device\r\n");
    shell_write("  about      ALTROM information\r\n");

}

static void shell_execute(char *line)
{
    char *cmd;
    char *args;

    line = skip_spaces(line);

    if (!*line)
        return;

    cmd = line;

    while (*line && *line != ' ' && *line != '\t')
        line++;

    if (*line) {
        *line++ = '\0';
        args = skip_spaces(line);
    } else {
        args = line;
    }
    if (str_equal(cmd, "echo")) {
        shell_write(args);
        shell_write("\r\n");
        return;
    }

    /* Preserve original arguments for echo and single-argument commands. */
    char *raw_args = args;
    char *argv[MAX_ARGS];
    int argc = parse_args(args, argv);

    if (str_equal(cmd, "help") || str_equal(cmd, "?")) {
        shell_help();
    }
    else if (str_equal(cmd, "clear")) {
        shell_write("\x1B[2J\x1B[H");
    }
    else if (str_equal(cmd, "about")) {
        shell_write("ALTROM Lite Shell\r\n");
        shell_write("Running over USB CDC ACM\r\n");
    }
    else if (str_equal(cmd, "poweroff")) {
        shell_write("Powering off...\r\n");
	delay_ms(500);
        Release_Battery_Power_Hold();
        for (;;){}
    }
    else if (str_equal(cmd, "kp_led")) {
        if (argc == 1 && str_equal(argv[0], "on"))
            KP_BL = KP_BL_ON;
        else if (argc == 1 && str_equal(argv[0], "off"))
            KP_BL = KP_BL_OFF;
        else
            shell_write("kp_led <on/off>\r\n");
    }
    else if (str_equal(cmd, "peek")) {
        if (argc != 1) {
            shell_write("peek <address in hex>\r\n");
        } else {
            int64_t addr = parse_hex(argv[0]);

            if (addr == -1) {
                shell_write("Invalid address\r\n");
            } else {
                uint8_t value = *(volatile uint8_t *)(uintptr_t)addr;
                shell_write(hex_str(value));
                shell_write("\r\n");
            }
        }
    }
    else if (str_equal(cmd, "poke")) {
        if (argc != 2) {
            shell_write("poke <value in hex> <address in hex>\r\n");
        } else {
            int64_t value = parse_hex(argv[0]);
            int64_t addr = parse_hex(argv[1]);

            if (addr == -1 || value == -1) {
                shell_write("Invalid hex argument\r\n");
            } else {
                *(volatile uint8_t *)(uintptr_t)addr = (uint8_t)value;
                shell_write("OK\r\n");
            }
        }
    }
    else if (str_equal(cmd, "wdt")) {
        if (argc != 1) {
            shell_write("wdt <on|off>\r\n");
        } else {
            char *set = argv[0];
            if (fs_str_equal(set,"on")) {
                shell_write("WDT enabled\r\n");
		watchdog_init(5);
            } else {
                shell_write("WDT disabled\r\n");
		watchdog_disable();
            }
        }
    }
#ifdef SD_SUPPORT
    else if (str_equal(cmd, "ls")) {
        if (fs_list(shell_ls_entry) < 0)
            shell_write("Failed to open directory\r\n");
    }
    else if (str_equal(cmd, "cd")) {
        if (argc != 1) {
            shell_write("Usage: cd <directory>\r\n");
        }
        else if (fs_chdir(argv[0]) != 0) {
            shell_write("Cannot change directory\r\n");
        }
    }
    else if (str_equal(cmd, "pwd")) {
        shell_write(fs_getcwd());
        shell_write("\r\n");
    }
    else if (str_equal(cmd, "load")) {
    if (argc != 2) {
        shell_write("Usage: load <filename> <address>\r\n");
    } else {
        char f_path[FS_MAX_PATH];

        fs_make_path(f_path, fs_getcwd(), argv[0]);

        int result = load_file(f_path,(uint32_t)parse_hex(argv[1]));

        if (result < 0) {
            shell_write("Failed to load file!\r\n");
        } else {
            shell_write("Loaded ");
            shell_write(hex_str((uint32_t)result));
            shell_write(" bytes\r\n");
        }
    }
}

#endif
    else if(str_equal(cmd, "jump")){
	if(argc!=1)
      	    shell_write("jump <addr>\r\n");
        else
            //jump(parse_hex(argv[1]));
            jump((uint32_t)parse_hex(argv[0]));
    }
    else {
        shell_write("Unknown command: ");
        shell_write(cmd);
        shell_write("\r\nType 'help' for commands.\r\n");
    }
}

/* -------------------------------------------------- */
/* Input                                                 */
/* -------------------------------------------------- */

static void shell_prompt(void)
{
    shell_write("[altrom lite]# ");
}

static void shell_newline(void)
{
    shell_write("\r\n");

    if (input_overflow) {
        shell_write("Error: input line too long.\r\n");
    } else {
        input[input_len] = '\0';
        shell_execute(input);
    }

    input_len = 0;
    input_overflow = 0;

    shell_prompt();
}

static void shell_input_char(char c)
{
    if (skip_lf) {
        skip_lf = 0;

        if (c == '\n')
            return;
    }

    if (c == '\r') {
        skip_lf = 1;
        shell_newline();
        return;
    }

    if (c == '\n') {
        shell_newline();
        return;
    }

    if (c == 3) {
        shell_write("^C\r\n");

        input_len = 0;
        input_overflow = 0;

        shell_prompt();
        return;
    }

    if (c == 8 || c == 127) {
        if (input_len > 0) {
            input_len--;
            shell_write("\b \b");
        }
        return;
    }

    if ((unsigned char)c < 32)
        return;

    if (input_len < SHELL_INPUT_SIZE - 1 && !input_overflow) {
        input[input_len++] = c;

        char echo_char[2] = { c, '\0' };
        shell_write(echo_char);
    } else {
        input_overflow = 1;
    }
}

/* -------------------------------------------------- */
/* Main shell loop                                      */
/* -------------------------------------------------- */

void altrom_shell_run(void)
{
    shell_write("\r\n");
    shell_write("================================\r\n");
    shell_write("       ALTROM USB SHELL\r\n");
    shell_write("================================\r\n");
    shell_write("Type 'help' for commands.\r\n\r\n");

    shell_prompt();

    while (1) {
        uint8_t c;

        usb_poll();
	watchdog_feed();
	if(!KP_LEFT){
		watchdog_reset();
	}
        if (usb_read(&c, 1) > 0)
            shell_input_char((char)c);
    }
}

