/*
 *  textwrap.h - break a message into short lines for a requester
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  EasyRequest and MUI_Request do not wrap a %s argument: a long sentence becomes one line
 *  wider than a 640 pixel screen and its end cannot be read (found on the guest with the
 *  68060 copyback warning). Pure; tests/textwrap_test.c.
 */
#ifndef AMITOSH_TEXTWRAP_H
#define AMITOSH_TEXTWRAP_H

/* Copy `in` to `out` (outlen bytes, always terminated), breaking at spaces so that no line is
   longer than `width` characters unless a single word is. Line feeds in `in` are kept. */
static inline void text_wrap(const char *in, char *out, int outlen, int width)
{
	int o = 0, col = 0, i = 0;
	if (outlen < 1)
		return;
	while (in[i] && o < outlen - 2) {
		if (in[i] == '\n') {
			out[o++] = '\n'; col = 0; i++;
			continue;
		}
		if (in[i] == ' ') {
			int w = 0;
			while (in[i + 1 + w] && in[i + 1 + w] != ' ' && in[i + 1 + w] != '\n')
				w++;
			if (col > 0 && col + 1 + w > width) {
				out[o++] = '\n'; col = 0; i++;
				continue;
			}
		}
		out[o++] = in[i++];
		col++;
	}
	out[o] = 0;
}

#endif
