/* =========================================================
   CONFIGURATION
   ========================================================= */

#ifndef BMP_MAX_WIDTH
#define BMP_MAX_WIDTH 1024
#endif

#ifndef BMP_MAX_HEIGHT
#define BMP_MAX_HEIGHT 4096
#endif

#define BMP_OK              0
#define BMP_OPEN_ERROR     -1
#define BMP_READ_ERROR     -2
#define BMP_FORMAT_ERROR   -3
#define BMP_SEEK_ERROR     -4

#define BMP_BI_RGB          0

/* =========================================================
   BUFFERS
   ========================================================= */

/* 1024 * 4 = 4096 bytes */
static uint8_t bmp_row[BMP_MAX_WIDTH * 4];

static uint16_t bmp_palette[256];
static uint32_t bmp_palette_count;

/* =========================================================
   COLOR CONVERSION
   ========================================================= */

static uint16_t bmp_rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return ((uint16_t)(r & 0xF8) << 8) |
           ((uint16_t)(g & 0xFC) << 3) |
           ((uint16_t)b >> 3);
}

static uint16_t bmp_rgb555_to_565(uint16_t pixel)
{
    uint16_t r = (pixel >> 10) & 0x1F;
    uint16_t g = (pixel >> 5) & 0x1F;
    uint16_t b = pixel & 0x1F;

    uint16_t g6 = (g << 1) | (g >> 4);

    return (r << 11) | (g6 << 5) | b;
}

/* =========================================================
   LITTLE-ENDIAN READERS
   ========================================================= */

static uint16_t bmp_read16(const uint8_t *p)
{
    return (uint16_t)p[0] |
           ((uint16_t)p[1] << 8);
}

static uint32_t bmp_read32(const uint8_t *p)
{
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

/* =========================================================
   PIXEL DECODER
   ========================================================= */

static uint16_t bmp_get_pixel(
    const uint8_t *row,
    uint32_t x,
    uint16_t bpp
)
{
    switch (bpp)
    {
        case 8:
        {
            uint8_t index = row[x];

            if (index >= bmp_palette_count)
                return COL_BLACK;

            return bmp_palette[index];
        }

        case 16:
        {
            uint16_t pixel = bmp_read16(&row[x * 2]);
            return bmp_rgb555_to_565(pixel);
        }

        case 24:
        {
            const uint8_t *p = &row[x * 3];
            return bmp_rgb565(p[2], p[1], p[0]);
        }

        case 32:
        {
            const uint8_t *p = &row[x * 4];
            return bmp_rgb565(p[2], p[1], p[0]);
        }
    }

    return COL_BLACK;
}

/* =========================================================
   DRAW BMP
   ========================================================= */

/*
 * Draws a BMP inside the specified rectangle.
 *
 * x, y       = top-left corner of destination rectangle
 * width      = destination rectangle width
 * height     = destination rectangle height
 *
 * Preserves aspect ratio and centers the image.
 *
 * Supported:
 *   8-bit  indexed
 *   16-bit RGB555
 *   24-bit RGB
 *   32-bit RGB
 *
 * Compression: BI_RGB only.
 */

int draw_bmp(
    const char *path,
    int x,
    int y,
    int width,
    int height
)
{
    fat_file_t file;
    uint8_t header[54];

    /* =====================================================
       VALIDATE DESTINATION
       ===================================================== */

    if (!path || width <= 0 || height <= 0)
        return BMP_FORMAT_ERROR;

    if (x < 0 || y < 0 ||
        x >= LCD_W || y >= LCD_H)
        return BMP_FORMAT_ERROR;

    if (width > LCD_W - x ||
        height > LCD_H - y)
        return BMP_FORMAT_ERROR;

    /* =====================================================
       OPEN FILE
       ===================================================== */

    if (fat_open(&file, path) != FAT_OK)
        return BMP_OPEN_ERROR;

    if (file.size < 54U)
        return BMP_FORMAT_ERROR;

    /* =====================================================
       READ HEADER
       ===================================================== */

    if (fat_read(&file, header, 54) != 54)
        return BMP_READ_ERROR;

    if (header[0] != 'B' || header[1] != 'M')
        return BMP_FORMAT_ERROR;

    uint32_t pixel_offset = bmp_read32(header + 10);
    uint32_t dib_size = bmp_read32(header + 14);

    int32_t src_width_signed =
        (int32_t)bmp_read32(header + 18);

    int32_t src_height_signed =
        (int32_t)bmp_read32(header + 22);

    uint16_t planes = bmp_read16(header + 26);
    uint16_t bpp = bmp_read16(header + 28);

    uint32_t compression = bmp_read32(header + 30);
    uint32_t colors_used = bmp_read32(header + 46);

    /* =====================================================
       VALIDATE FORMAT
       ===================================================== */

    if (dib_size < 40)
        return BMP_FORMAT_ERROR;

    if (src_width_signed <= 0 ||
        src_height_signed == 0 ||
        src_height_signed == INT32_MIN)
        return BMP_FORMAT_ERROR;

    if (planes != 1)
        return BMP_FORMAT_ERROR;

    if (bpp != 8 && bpp != 16 &&
        bpp != 24 && bpp != 32)
        return BMP_FORMAT_ERROR;

    if (compression != BMP_BI_RGB)
        return BMP_FORMAT_ERROR;

    uint32_t src_width = (uint32_t)src_width_signed;

    uint32_t src_height = src_height_signed < 0
        ? (uint32_t)(-src_height_signed)
        : (uint32_t)src_height_signed;

    if (src_width > BMP_MAX_WIDTH ||
        src_height > BMP_MAX_HEIGHT)
        return BMP_FORMAT_ERROR;

    /* =====================================================
       VALIDATE FILE LAYOUT
       ===================================================== */

    uint32_t row_size =
        ((src_width * bpp + 31U) >> 5) << 2;

    if (row_size > sizeof(bmp_row))
        return BMP_FORMAT_ERROR;

    if (dib_size > file.size - 14U)
        return BMP_FORMAT_ERROR;

    uint32_t palette_offset = 14U + dib_size;

    if (pixel_offset < palette_offset ||
        pixel_offset > file.size)
        return BMP_FORMAT_ERROR;

    if (row_size == 0 ||
        src_height > (file.size - pixel_offset) / row_size)
        return BMP_FORMAT_ERROR;

    /* =====================================================
       LOAD PALETTE
       ===================================================== */

    bmp_palette_count = 0;

    if (bpp == 8)
    {
        uint32_t count = colors_used ? colors_used : 256U;

        if (count > 256U)
            return BMP_FORMAT_ERROR;

        uint32_t bytes = count * 4U;

        if (bytes > pixel_offset - palette_offset)
            return BMP_FORMAT_ERROR;

        uint8_t palette_data[1024];

        if (fat_seek(&file, palette_offset) != FAT_OK)
            return BMP_SEEK_ERROR;

        if (fat_read(&file, palette_data, bytes) != (int)bytes)
            return BMP_READ_ERROR;

        for (uint32_t i = 0; i < count; i++)
        {
            const uint8_t *p = &palette_data[i * 4];

            bmp_palette[i] = bmp_rgb565(
                p[2], p[1], p[0]
            );
        }

        bmp_palette_count = count;
    }

    /* =====================================================
       CALCULATE OUTPUT SIZE
       ===================================================== */

    uint32_t box_width = (uint32_t)width;
    uint32_t box_height = (uint32_t)height;

    uint32_t dst_width;
    uint32_t dst_height;

    /*
     * Compare aspect ratios without floating point.
     */

    if (src_width * box_height >
        src_height * box_width)
    {
        dst_width = box_width;

        dst_height =
            (src_height * box_width) / src_width;
    }
    else
    {
        dst_height = box_height;

        dst_width =
            (src_width * box_height) / src_height;
    }

    if (dst_width == 0)
        dst_width = 1;

    if (dst_height == 0)
        dst_height = 1;

    int offset_x =
        x + (int)((box_width - dst_width) / 2U);

    int offset_y =
        y + (int)((box_height - dst_height) / 2U);

    /* =====================================================
       SEEK TO PIXEL DATA
       ===================================================== */

    if (fat_seek(&file, pixel_offset) != FAT_OK)
        return BMP_SEEK_ERROR;

    /* =====================================================
       RENDER
       ===================================================== */

    uint32_t current_source_row = 0;

    if (fat_read(&file, bmp_row, row_size) != (int)row_size)
        return BMP_READ_ERROR;

    for (uint32_t step = 0; step < dst_height; step++)
    {
        watchdog_feed();

        /*
         * BMP positive height = bottom-up.
         * BMP negative height = top-down.
         */

        uint32_t dy = src_height_signed > 0
            ? dst_height - 1U - step
            : step;

        uint32_t logical_y =
            (dy * src_height) / dst_height;

        uint32_t source_y = src_height_signed > 0
            ? src_height - 1U - logical_y
            : logical_y;

        /*
         * Advance through source rows.
         * Rows are read sequentially from the file.
         */

        while (current_source_row < source_y)
        {
            if (fat_read(&file, bmp_row, row_size)
                != (int)row_size)
                return BMP_READ_ERROR;

            current_source_row++;
        }

        int dst_y = offset_y + (int)dy;

        for (uint32_t dx = 0; dx < dst_width; dx++)
        {
            uint32_t sx =
                (dx * src_width) / dst_width;

            uint16_t color = bmp_get_pixel(
                bmp_row, sx, bpp
            );

            fb_pixel(
                offset_x + (int)dx,
                dst_y,
                color
            );
        }
    }

    return BMP_OK;
}
