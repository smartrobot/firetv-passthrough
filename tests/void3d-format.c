/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/mvc3d/ps7718/void3d_format.h"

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
	puts("Void3D: four CRC vectors, marker pixels, layout and invalid inputs passed");
	return 0;
}
