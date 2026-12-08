/*
 *  buttonq.h - mouse button states waiting for the Mac (host-testable)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *  One writer, one reader.
 */

#ifndef BUTTONQ_H
#define BUTTONQ_H

#define BUTTONQ_SIZE 16

struct buttonq {
	volatile unsigned int read, write;
	unsigned char state[BUTTONQ_SIZE];
};

static inline int buttonq_empty(const struct buttonq *q)
{
	return q->read == q->write;
}

/* When full the newest entry is replaced, so that the final state is right */
static inline void buttonq_put(struct buttonq *q, int state)
{
	const unsigned int w = q->write, next = (w + 1) % BUTTONQ_SIZE;
	if (next == q->read)
		q->state[(w + BUTTONQ_SIZE - 1) % BUTTONQ_SIZE] = state;
	else {
		q->state[w] = state;
		q->write = next;
	}
}

/* -1 when empty */
static inline int buttonq_get(struct buttonq *q)
{
	if (buttonq_empty(q))
		return -1;
	const int s = q->state[q->read];
	q->read = (q->read + 1) % BUTTONQ_SIZE;
	return s;
}

#endif
