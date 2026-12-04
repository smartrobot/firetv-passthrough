/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MVC3D_VOID3D_FORMAT_H
#define MVC3D_VOID3D_FORMAT_H

/* Pixel coordinates from website/guide/void-3d.md. No HDMI 3D signalling. */
#define VOID3D_WIDTH 3840U
#define VOID3D_HEIGHT 2160U
#define VOID3D_BOTTOM_Y 1080U
#define VOID3D_MARKER_X 1920U
#define VOID3D_MARKER_WIDTH 1536U
#define VOID3D_MARKER_HEIGHT 32U
#define VOID3D_SYMBOL_SIZE 32U

struct void3d_layout {
	unsigned int eye_width, eye_height;
	unsigned int stack_height, gap;
	unsigned char marker[6];
};

/* Both eye surfaces have the same dimensions. Right-first describes output order. */
static inline int void3d_layout_init(struct void3d_layout *layout,
				   unsigned int width, unsigned int height,
				   unsigned int right_first)
{
	unsigned int crc = 0xffffffffU;
	unsigned int i, bit;
	unsigned char flags;

	if (!layout || right_first > 1 ||
	    !((width == 1920 && height == 1080) || (width == 1280 && height == 720)))
		return -1;
	flags = (height == 720 ? 4 : 0) | (right_first ? 1 : 2);
	layout->eye_width = width;
	layout->eye_height = height;
	layout->gap = VOID3D_BOTTOM_Y - height;
	layout->stack_height = VOID3D_BOTTOM_Y + height;
	layout->marker[0] = 0xb1;
	layout->marker[1] = flags;
	/* CRC-32/ISO-HDLC over the sync/version and flags bytes. */
	for (i = 0; i < 2; i++) {
		crc ^= layout->marker[i];
		for (bit = 0; bit < 8; bit++)
			crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320U : 0);
	}
	crc ^= 0xffffffffU;
	for (i = 0; i < 4; i++)
		layout->marker[2 + i] = (unsigned char)(crc >> (24 - 8 * i));
	return 0;
}

/* Call only within the marker rectangle. The caller supplies output colour codes. */
static inline unsigned int void3d_marker_white(const struct void3d_layout *layout,
					      unsigned int x)
{
	unsigned int symbol = x / VOID3D_SYMBOL_SIZE;

	return (layout->marker[symbol / 8] >> (7 - symbol % 8)) & 1;
}

#endif
