/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/mvc3d/ps7718/void3d_format.h"

static void check_raster(const struct void3d_layout *layout,
			 const unsigned char expected[6])
{
	enum { STRIDE = 1536 * 4 + 13, SIZE = STRIDE * 32 };
	static unsigned char buffer[SIZE + 2];
	unsigned int range, x, y;
	unsigned long minimum = STRIDE * 31 + 1536 * 4;

	for (range = 0; range < 2; range++) {
		unsigned char black = range ? 16 : 0, white = range ? 235 : 255;
		unsigned char decoded[6] = {0};

		memset(buffer, 0xa5, sizeof(buffer));
		assert(!void3d_marker_rgba8(layout, buffer + 1, minimum,
					  STRIDE, black, white));
		assert(buffer[0] == 0xa5 && buffer[SIZE + 1] == 0xa5);
		for (y = 0; y < 32; y++) {
			const unsigned char *row = buffer + 1 + y * STRIDE;

			for (x = 0; x < 1536; x++) {
				unsigned int symbol = x / 32;
				unsigned char value =
					(expected[symbol / 8] & (0x80 >> (symbol % 8)))
					? white : black;
				assert(row[4 * x] == value);
				assert(row[4 * x + 1] == value);
				assert(row[4 * x + 2] == value);
				assert(row[4 * x + 3] == 255);
			}
			for (x = 1536 * 4; x < STRIDE; x++)
				assert(row[x] == 0xa5);
		}
		/* Receiver: row zero, green channel, symbol centres, numeric thresholds. */
		for (x = 0; x < 48; x++) {
			unsigned char sample = buffer[1 + 4 * (32 * x + 16) + 1];
			assert(sample <= 63 || sample >= 192);
			decoded[x / 8] |= (sample >= 192) << (7 - x % 8);
		}
		assert(!memcmp(decoded, expected, 6));
	}
	memset(buffer, 0xa5, sizeof(buffer));
	assert(void3d_marker_rgba8(layout, buffer + 1, minimum - 1, STRIDE, 0, 255) < 0);
	assert(void3d_marker_rgba8(layout, buffer + 1, SIZE, 6143, 0, 255) < 0);
	assert(void3d_marker_rgba8(layout, buffer + 1, SIZE, ~0U, 0, 255) < 0);
	assert(void3d_marker_rgba8(layout, buffer + 1, SIZE, STRIDE, 235, 16) < 0);
	assert(void3d_marker_rgba8(layout, buffer + 1, SIZE, STRIDE, 0, 0) < 0);
	assert(void3d_marker_rgba8(NULL, buffer + 1, SIZE, STRIDE, 0, 255) < 0);
	assert(void3d_marker_rgba8(layout, NULL, SIZE, STRIDE, 0, 255) < 0);
	for (x = 0; x < sizeof(buffer); x++)
		assert(buffer[x] == 0xa5);
}

int main(void)
{
	/* Independent published vectors from the Void3D specification. */
	static const unsigned char markers[4][6] = {
		{0xb1, 0x02, 0x52, 0x09, 0xec, 0x2a},
		{0xb1, 0x01, 0xcb, 0x00, 0xbd, 0x90},
		{0xb1, 0x06, 0x55, 0x64, 0x28, 0x33},
		{0xb1, 0x05, 0xcc, 0x6d, 0x79, 0x89},
	};
	struct void3d_layout l, before;
	unsigned int i, x;
	for (i = 0; i < 4; i++) {
		unsigned char decoded[6] = {0};
		assert(!void3d_layout_init(&l, i < 2 ? 1920 : 1280,
					 i < 2 ? 1080 : 720, i % 2));
		assert(!memcmp(l.marker, markers[i], 6));
		check_raster(&l, markers[i]);
		assert(l.eye_height + l.gap == 1080);
		assert(l.stack_height == 1080 + l.eye_height);
		/* Sample the receiver's symbol centres, then check every pixel in each run. */
		for (x = 0; x < 48; x++) {
			unsigned int pixel, white = void3d_marker_white(&l, x * 32 + 16);
			decoded[x / 8] |= white << (7 - x % 8);
			for (pixel = x * 32; pixel < (x + 1) * 32; pixel++)
				assert(void3d_marker_white(&l, pixel) == white);
		}
		assert(!memcmp(decoded, markers[i], 6));
	}
	before = l;
	assert(void3d_layout_init(&l, 1920, 1088, 0) < 0);
	assert(!memcmp(&l, &before, sizeof(l)));
	assert(void3d_layout_init(&l, 1280, 1080, 0) < 0);
	assert(void3d_layout_init(&l, 1920, 1080, 2) < 0);
	assert(void3d_layout_init(NULL, 1920, 1080, 0) < 0);
	puts("Void3D: four CRC vectors, RGBA receiver round trips, bounds and layout passed");
	return 0;
}
