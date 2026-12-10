/*
 *  ether_nat.cpp - Built-in NAT network mode ("ether nat")
 *
 *  Part of Amitosh. No SANA-II card needed: the Mac sees an ordinary
 *  Ethernet driver, but the frames it sends are terminated here and turned
 *  into bsdsocket.library calls of the Amiga's own TCP/IP stack (AmiTCP,
 *  Roadshow, Miami, ...). This is a user-space NAT in the style of SLiRP.
 *
 *  Virtual network (10.0.2.0/24):
 *      Mac      10.0.2.15   (handed out by the built-in DHCP responder)
 *      gateway  10.0.2.2    (answers ARP, ping; "10.0.2.2" also reaches the
 *                            Amiga itself, as 127.0.0.1)
 *      DNS      10.0.2.3    (queries are answered with the Amiga resolver)
 *
 *  What is handled: ARP, RARP, DHCP/BOOTP, ICMP echo to the gateway, UDP
 *  (generic forwarding plus DNS), TCP (one proxied socket per connection).
 *  Everything else (IPv6, AppleTalk, IP fragments, ICMP to the outside,
 *  incoming connections) is dropped.
 *
 *  Threading: one Amiga process ("Amitosh NAT Task") opens bsdsocket.library
 *  (a library base is per task) and loops on WaitSelect(). The emulator task
 *  only copies frames into a transmit ring (ether_write) and runs received
 *  frames out of a receive ring (EtherInterrupt). Both rings have a single
 *  producer and a single consumer, so they need no locks. The Mac is never
 *  blocked: ether_write completes immediately and drops a frame when the
 *  ring is full (TCP retransmits).
 *
 *  Known limits: gethostbyname() blocks the worker (not the Mac) while a
 *  DNS lookup is pending; no window scaling, no SACK, no out-of-order
 *  reassembly (the Mac retransmits).
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/bsdsocket.h>
#include <sys/time.h>
#include <sys/errno.h>
#include <sys/ioctl.h>
#include <bsdsocket/socketbasetags.h>
#include <netinet/in.h>
#include <netdb.h>

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "macos_util.h"
#include "ether.h"
#include "ether_defs.h"
#include "prefs.h"
#include "ether_nat.h"

#define DEBUG 0
#include "debug.h"


// ---------------------------------------------------------------------
//  Configuration
// ---------------------------------------------------------------------

#define MAC_IP		0x0A00020FUL	// 10.0.2.15
#define GW_IP		0x0A000202UL	// 10.0.2.2
#define DNS_IP		0x0A000203UL	// 10.0.2.3
#define NET_MASK	0xFFFFFF00UL
#define BCAST_IP	0x0A0002FFUL	// 10.0.2.255
#define LOOPBACK_IP	0x7F000001UL

static const uint8 gw_mac[6] = {0x52, 0x55, 0x0A, 0x00, 0x02, 0x02};
static const uint8 mac_mac[6] = {0x02, 0x41, 0x4D, 0x54, 0x53, 0x48};	// locally administered
static const uint8 bcast_mac[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

#define RX_FRAMES	24			// frames NAT -> Mac
#define TX_FRAMES	16			// frames Mac -> NAT
#define FRAME_MAX	1514

#define MAX_TCP		16
#define MAX_UDP		16
#define TCP_RXBUF	8192		// remote -> Mac, kept until the Mac acknowledges
#define TCP_TXBUF	4096		// Mac -> remote, kept until the socket takes it
#define TCP_MSS		1460
#define TICKS		50			// DateStamp ticks per second
#define TCP_RTO		(TICKS * 3 / 2)
#define TCP_CONNECT_TIMEOUT	(TICKS * 30)
#define TCP_IDLE_TIMEOUT	(TICKS * 60 * 20)
#define TCP_TIMEWAIT		(TICKS * 4)
#define UDP_IDLE_TIMEOUT	(TICKS * 60)
#define DNS_CACHE	8
#define DNS_TTL		(TICKS * 300)
#define NAT_STACK	65536		// gethostbyname() of some stacks runs deep on the caller's stack
#define STACK_GUARD	512			// lowest bytes of the worker stack, checked for a pattern


// ---------------------------------------------------------------------
//  Global state
// ---------------------------------------------------------------------

struct Frame {
	uint16 len;
	uint8 data[FRAME_MAX + 2];
};

static Frame *rx_ring = NULL;				// worker -> emulator
static Frame *tx_ring = NULL;				// emulator -> worker
static volatile ULONG rx_head, rx_tail;		// producer / consumer indices
static volatile ULONG tx_head, tx_tail;

struct Handler {
	uint16 type;
	uint32 handler;
};
#define MAX_HANDLERS 8
static Handler handlers[MAX_HANDLERS];
static int num_handlers = 0;

extern struct Task *MainTask;				// from main_amiga.cpp

static struct Process *nat_proc = NULL;
static volatile bool nat_error;				// worker could not initialise
static volatile ULONG wake_mask = 0;		// signal the emulator uses to wake the worker
static volatile struct Task *worker_task = NULL;
static bool rx_dirty = false;

struct Library *SocketBase = NULL;			// worker only
static long nat_errno = 0;

// Set by the emulator task when the Mac's TCP/IP stack (re)attaches or detaches its IP
// handler: every connection of the old stack instance is dropped by the worker.
static volatile ULONG reset_req = 0, reset_done = 0;

extern "C" void mlog(const char *, ...);	// kprintf.c: safe from any task, no DOS

// A NAT problem is one ERROR line in the host log, not memory corruption.
// Each kind is logged a few times only, so a flood of bad frames cannot fill the log.
enum {E_WDS, E_RXLEN, E_ATTACH, E_STACK, E_TABLE, E_TCPSTATE, E_KINDS};
static uint8 err_count[E_KINDS];
#define NAT_ERR(kind, ...) do { if (err_count[kind] < 5) { err_count[kind]++; mlog(__VA_ARGS__); } } while (0)

static uint8 pkt[1600];						// frame under construction (worker)
static uint16 ip_id = 1;
static uint32 iss_counter = 0x1000;


// ---------------------------------------------------------------------
//  Byte helpers (the 68k is big endian like the wire, but be alignment safe)
// ---------------------------------------------------------------------

static inline uint16 get16(const uint8 *p) { return (p[0] << 8) | p[1]; }
static inline uint32 get32(const uint8 *p) { return ((uint32)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
static inline void put16(uint8 *p, uint32 v) { p[0] = v >> 8; p[1] = v; }
static inline void put32(uint8 *p, uint32 v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

static ULONG now_ticks(void)
{
	struct DateStamp ds;
	DateStamp(&ds);
	return (ULONG)ds.ds_Days * (24UL * 60 * 60 * TICKS) + (ULONG)ds.ds_Minute * (60 * TICKS) + (ULONG)ds.ds_Tick;
}

static inline bool older(ULONG since, ULONG limit)
{
	return (ULONG)(now_ticks() - since) > limit;
}

static uint32 csum_acc(uint32 sum, const uint8 *p, int len)
{
	while (len > 1) {
		sum += (p[0] << 8) | p[1];
		p += 2;
		len -= 2;
	}
	if (len)
		sum += p[0] << 8;
	return sum;
}

static uint16 csum_fin(uint32 sum)
{
	while (sum >> 16)
		sum = (sum & 0xffff) + (sum >> 16);
	return (~sum) & 0xffff;
}

static uint16 l4_csum(uint8 proto, uint32 src, uint32 dst, const uint8 *l4, int l4len)
{
	uint32 sum = (src >> 16) + (src & 0xffff) + (dst >> 16) + (dst & 0xffff) + proto + l4len;
	return csum_fin(csum_acc(sum, l4, l4len));
}

static inline bool same_subnet(uint32 a, uint32 b)
{
	return ((a ^ b) & NET_MASK) == 0;
}

// Address as seen by the Amiga stack: the gateway is the Amiga itself
static inline uint32 host_ip(uint32 ip)
{
	return ip == GW_IP ? LOOPBACK_IP : ip;
}

static inline uint32 mac_ip_view(uint32 ip)
{
	return ip == LOOPBACK_IP ? GW_IP : ip;
}


// ---------------------------------------------------------------------
//  Frames towards the Mac
// ---------------------------------------------------------------------

#ifdef AMITOSH_VIDLOG
extern "C" void vlog(const char *, ...);
#define NLOG(...) vlog(__VA_ARGS__)
#else
#define NLOG(...) do {} while (0)
#endif

#ifdef AMITOSH_VIDLOG
static void st_rx(const uint8 *f, int len);
#endif

static void to_mac(const uint8 *frame, int len)
{
#ifdef AMITOSH_VIDLOG
	st_rx(frame, len);
#endif
	if (len >= 14) {
		unsigned t = (frame[12] << 8) | frame[13];
		if (t == 0x0800 && len >= 34)
			NLOG("NAT to-mac IP proto %ld len %ld flags %lx\n", (long)frame[23], (long)len,
				(long)(frame[23] == 6 && len >= 48 ? frame[47] : 0));
		else
			NLOG("NAT to-mac type %lx len %ld\n", (long)t, (long)len);
	}
	if (len < 60 && len >= 14 && frame == pkt) {
		memset(pkt + len, 0, 60 - len);
		len = 60;
	}
	ULONG head = rx_head;
	ULONG next = (head + 1) % RX_FRAMES;
	if (next == rx_tail || len > FRAME_MAX)
		return;					// ring full: drop
	Frame *f = &rx_ring[head];
	f->len = len;
	memcpy(f->data, frame, len);
	rx_head = next;
	rx_dirty = true;
}

static void flush_irq(void)
{
	if (rx_dirty) {
		rx_dirty = false;
		SetInterruptFlag(INTFLAG_ETHER);
		TriggerInterrupt();
	}
}

// Wrap l4 data already placed at pkt + 34 into IP and Ethernet and send it
static void finish_ip(uint8 proto, uint32 src, uint32 dst, int l4len, const uint8 *dmac)
{
	uint8 *ip = pkt + 14;
	ip[0] = 0x45;
	ip[1] = 0;
	put16(ip + 2, 20 + l4len);
	put16(ip + 4, ip_id++);
	put16(ip + 6, 0);
	ip[8] = 64;
	ip[9] = proto;
	put16(ip + 10, 0);
	put32(ip + 12, src);
	put32(ip + 16, dst);
	put16(ip + 10, csum_fin(csum_acc(0, ip, 20)));
	memcpy(pkt, dmac, 6);
	memcpy(pkt + 6, gw_mac, 6);
	put16(pkt + 12, 0x0800);
	to_mac(pkt, 34 + l4len);
}

static void send_udp(uint32 src, uint16 sport, uint32 dst, uint16 dport, const uint8 *data, int len, const uint8 *dmac)
{
	if (len > 1472)
		return;
	uint8 *u = pkt + 34;
	put16(u, sport);
	put16(u + 2, dport);
	put16(u + 4, 8 + len);
	put16(u + 6, 0);
	memcpy(u + 8, data, len);
	uint16 c = l4_csum(17, src, dst, u, 8 + len);
	put16(u + 6, c ? c : 0xffff);
	finish_ip(17, src, dst, 8 + len, dmac);
}


// ---------------------------------------------------------------------
//  Ring buffers for TCP
// ---------------------------------------------------------------------

struct Ring {
	uint8 *buf;
	uint16 size, off, len;
};

static inline uint16 ring_free(const Ring &r) { return r.size - r.len; }

static uint16 ring_free_contig(const Ring &r)
{
	uint32 w = r.off + r.len;
	if (w >= r.size)
		w -= r.size;
	uint16 c = r.size - w, f = ring_free(r);
	return c < f ? c : f;
}

static uint16 ring_data_contig(const Ring &r)
{
	uint16 c = r.size - r.off;
	return c < r.len ? c : r.len;
}

static uint8 *ring_wptr(const Ring &r)
{
	uint32 w = r.off + r.len;
	if (w >= r.size)
		w -= r.size;
	return r.buf + w;
}

static void ring_put(Ring &r, const uint8 *d, uint16 n)
{
	while (n) {
		uint16 c = ring_free_contig(r);
		if (c > n)
			c = n;
		if (c == 0)
			break;
		memcpy(ring_wptr(r), d, c);
		r.len += c;
		d += c;
		n -= c;
	}
}

static void ring_get(const Ring &r, uint16 skip, uint8 *dst, uint16 n)
{
	uint32 p = r.off + skip;
	if (p >= r.size)
		p -= r.size;
	while (n) {
		uint16 c = r.size - p;
		if (c > n)
			c = n;
		memcpy(dst, r.buf + p, c);
		dst += c;
		n -= c;
		p = 0;
	}
}

static void ring_drop(Ring &r, uint16 n)
{
	if (n > r.len) {				// cannot happen; never let len wrap around
		NAT_ERR(E_TCPSTATE, "ERROR NAT: ring drop %ld > %ld", (long)n, (long)r.len);
		n = r.len;
	}
	uint32 o = r.off + n;
	if (o >= r.size)
		o -= r.size;
	r.off = o;
	r.len -= n;
}


// ---------------------------------------------------------------------
//  Connection tables
// ---------------------------------------------------------------------

enum {T_FREE = 0, T_CONNECTING, T_SYNACK, T_ESTAB, T_TIMEWAIT};

struct TcpConn {
	uint8 state;
	bool armed;						// sock was in the sets of the last WaitSelect()
	bool mac_fin, remote_eof, fin_sent, fin_acked, shut_wr;
	uint8 synacks;
	int sock;
	uint32 rip;						// remote address as the Mac sees it
	uint16 rport, mport;
	uint32 iss, snd_una, snd_nxt, rcv_nxt;
	uint32 mac_wnd;
	uint16 mss;
	uint16 adv_wnd;
	ULONG t_send, t_act, t_start, rto;
	Ring rx;						// remote -> Mac, starts at snd_una
	Ring tx;						// Mac -> remote
};

static TcpConn tcp[MAX_TCP];

struct UdpFlow {
	int sock;						// -1 = free
	bool armed;						// sock was in the set of the last WaitSelect()
	uint16 mport, rport;
	uint32 rip;
	ULONG t_act;
};

static UdpFlow udp[MAX_UDP];

struct DnsEntry {
	char name[64];
	uint32 ip[4];
	uint8 n;
	ULONG t;
};

static DnsEntry dns_cache[DNS_CACHE];
static int dns_next = 0;


// ---------------------------------------------------------------------
//  TCP
// ---------------------------------------------------------------------

// Emit one segment from the remote side to the Mac
static void tcp_emit(uint32 rip, uint16 rport, uint16 mport, uint32 seq, uint32 ack, uint8 flags,
					 uint16 wnd, const Ring *r, uint16 roff, uint16 dlen, bool with_mss)
{
	uint8 *t = pkt + 34;
	int hlen = with_mss ? 24 : 20;
	put16(t, rport);
	put16(t + 2, mport);
	put32(t + 4, seq);
	put32(t + 8, ack);
	t[12] = (hlen / 4) << 4;
	t[13] = flags;
	put16(t + 14, wnd);
	put16(t + 16, 0);
	put16(t + 18, 0);
	if (with_mss) {
		t[20] = 2;
		t[21] = 4;
		put16(t + 22, TCP_MSS);
	}
	if (dlen)
		ring_get(*r, roff, t + hlen, dlen);
	put16(t + 16, l4_csum(6, rip, MAC_IP, t, hlen + dlen));
	finish_ip(6, rip, MAC_IP, hlen + dlen, ether_addr);
}

static void tcp_rst_for(uint32 rip, uint16 rport, uint16 mport, uint32 seq, uint32 ack, uint8 in_flags, int dlen)
{
	if (in_flags & 0x10)			// ACK set: RST takes its sequence from it
		tcp_emit(rip, rport, mport, ack, 0, 0x04, 0, NULL, 0, 0, false);
	else {
		uint32 a = seq + dlen + ((in_flags & 0x02) ? 1 : 0) + ((in_flags & 0x01) ? 1 : 0);
		tcp_emit(rip, rport, mport, 0, a, 0x14, 0, NULL, 0, 0, false);
	}
}

static uint16 tcp_window(const TcpConn *c)
{
	uint16 f = ring_free(c->tx);
	return f;
}

static void tcp_ack(TcpConn *c)
{
	c->adv_wnd = tcp_window(c);
	tcp_emit(c->rip, c->rport, c->mport, c->snd_nxt, c->rcv_nxt, 0x10, c->adv_wnd, NULL, 0, 0, false);
}

static void tcp_release(TcpConn *c)
{
	if (c->sock >= 0) {
		CloseSocket(c->sock);
		c->sock = -1;
	}
	if (c->rx.buf) {
		FreeVec(c->rx.buf);
		c->rx.buf = NULL;
	}
	if (c->tx.buf) {
		FreeVec(c->tx.buf);
		c->tx.buf = NULL;
	}
}

static void tcp_abort(TcpConn *c, bool send_rst)
{
	if (send_rst && c->state >= T_SYNACK)
		tcp_emit(c->rip, c->rport, c->mport, c->snd_nxt, c->rcv_nxt, 0x14, 0, NULL, 0, 0, false);
	tcp_release(c);
	c->state = T_FREE;
}

static void tcp_timewait(TcpConn *c)
{
	tcp_release(c);
	c->state = T_TIMEWAIT;
	c->t_act = now_ticks();
}

// Send whatever the Mac's window allows from the remote->Mac buffer
static void tcp_output(TcpConn *c)
{
	if (c->state != T_ESTAB)
		return;
	uint32 inflight = c->snd_nxt - c->snd_una;
	uint32 data_inflight = inflight - (c->fin_sent ? 1 : 0);
	uint32 wnd = c->mac_wnd;
	if (wnd == 0 && inflight == 0 && c->rx.len > 0 && older(c->t_send, c->rto))
		wnd = 1;					// zero window probe

	while (c->rx.len > data_inflight && data_inflight < wnd) {
		uint32 n = c->rx.len - data_inflight;
		if (n > c->mss)
			n = c->mss;
		if (n > wnd - data_inflight)
			n = wnd - data_inflight;
		c->adv_wnd = tcp_window(c);
		tcp_emit(c->rip, c->rport, c->mport, c->snd_nxt, c->rcv_nxt, 0x18, c->adv_wnd, &c->rx, data_inflight, n, false);
		c->snd_nxt += n;
		data_inflight += n;
		c->t_send = now_ticks();
	}
	if (c->remote_eof && !c->fin_sent && c->rx.len == data_inflight) {
		c->adv_wnd = tcp_window(c);
		tcp_emit(c->rip, c->rport, c->mport, c->snd_nxt, c->rcv_nxt, 0x11, c->adv_wnd, NULL, 0, 0, false);
		c->snd_nxt++;
		c->fin_sent = true;
		c->t_send = now_ticks();
	}
}

static void tcp_connected(TcpConn *c)
{
	c->state = T_SYNACK;
	c->snd_una = c->iss;
	c->snd_nxt = c->iss + 1;
	c->synacks = 1;
	c->t_send = now_ticks();
	c->adv_wnd = tcp_window(c);
	tcp_emit(c->rip, c->rport, c->mport, c->iss, c->rcv_nxt, 0x12, c->adv_wnd, NULL, 0, 0, true);
}

static TcpConn *tcp_find(uint16 mport, uint32 rip, uint16 rport)
{
	for (int i = 0; i < MAX_TCP; i++) {
		TcpConn *c = &tcp[i];
		if (c->state != T_FREE && c->mport == mport && c->rip == rip && c->rport == rport)
			return c;
	}
	return NULL;
}

static void tcp_open(uint32 rip, uint16 rport, uint16 mport, uint32 seq, const uint8 *opts, int optlen)
{
	TcpConn *c = NULL;
	for (int i = 0; i < MAX_TCP; i++)
		if (tcp[i].state == T_FREE) {
			c = &tcp[i];
			break;
		}
	if (c == NULL) {			// reuse the oldest TIME_WAIT slot
		for (int i = 0; i < MAX_TCP; i++)
			if (tcp[i].state == T_TIMEWAIT) {
				c = &tcp[i];
				break;
			}
	}
	if (c == NULL) {			// table full: give up the connection idle the longest
		ULONG now = now_ticks(), age = 0;
		for (int i = 0; i < MAX_TCP; i++)
			if ((ULONG)(now - tcp[i].t_act) >= age) {
				age = now - tcp[i].t_act;
				c = &tcp[i];
			}
		NAT_ERR(E_TABLE, "WARNING NAT: all %ld TCP connections in use, dropping one idle %ld s",
			(long)MAX_TCP, (long)(age / TICKS));
		tcp_abort(c, true);
	}
	memset(c, 0, sizeof(*c));
	c->sock = -1;
	c->rip = rip;
	c->rport = rport;
	c->mport = mport;
	c->rcv_nxt = seq + 1;
	c->mss = 536;
	while (optlen > 0 && opts[0] != 0) {
		if (opts[0] == 1) {
			opts++;
			optlen--;
			continue;
		}
		if (optlen < 2 || opts[1] < 2 || opts[1] > optlen)
			break;
		if (opts[0] == 2 && opts[1] == 4) {
			c->mss = get16(opts + 2);
			if (c->mss > TCP_MSS)
				c->mss = TCP_MSS;
			if (c->mss < 64)
				c->mss = 536;
		}
		optlen -= opts[1];
		opts += opts[1];
	}
	c->rx.buf = (uint8 *)AllocVec(TCP_RXBUF, MEMF_PUBLIC);
	c->tx.buf = (uint8 *)AllocVec(TCP_TXBUF, MEMF_PUBLIC);
	c->rx.size = TCP_RXBUF;
	c->tx.size = TCP_TXBUF;
	c->rto = TCP_RTO;
	c->iss = (iss_counter += 0x10000 + now_ticks() * 7);
	c->t_start = c->t_act = now_ticks();
	if (c->rx.buf == NULL || c->tx.buf == NULL) {
		tcp_release(c);
		tcp_rst_for(rip, rport, mport, seq, 0, 0x02, 0);
		c->state = T_FREE;
		return;
	}

	c->sock = socket(AF_INET, SOCK_STREAM, 0);
	if (c->sock < 0) {
		tcp_release(c);
		tcp_rst_for(rip, rport, mport, seq, 0, 0x02, 0);
		c->state = T_FREE;
		return;
	}
	long on = 1;
	IoctlSocket(c->sock, FIONBIO, &on);
	struct sockaddr_in sa;
	memset(&sa, 0, sizeof(sa));
	sa.sin_len = sizeof(sa);
	sa.sin_family = AF_INET;
	sa.sin_port = rport;
	sa.sin_addr.s_addr = host_ip(rip);
	int r = connect(c->sock, (struct sockaddr *)&sa, sizeof(sa));
	if (r == 0) {
		tcp_connected(c);
	} else if (nat_errno == EINPROGRESS || nat_errno == EWOULDBLOCK) {
		c->state = T_CONNECTING;
	} else {
		tcp_release(c);
		tcp_rst_for(rip, rport, mport, seq, 0, 0x02, 0);
		c->state = T_FREE;
	}
}

// Move data between the Mac-facing buffers and the socket
static void tcp_pump(TcpConn *c)
{
	if (c->state != T_SYNACK && c->state != T_ESTAB)
		return;

	// Mac -> remote
	while (c->tx.len > 0) {
		int n = send(c->sock, (APTR)(c->tx.buf + c->tx.off), ring_data_contig(c->tx), 0);
		if (n > 0) {
			ring_drop(c->tx, n);
		} else if (n < 0 && (nat_errno == EWOULDBLOCK || nat_errno == EINTR)) {
			break;
		} else {
			tcp_abort(c, true);
			return;
		}
	}
	if (c->tx.len == 0 && c->mac_fin && !c->shut_wr) {
		shutdown(c->sock, 1);
		c->shut_wr = true;
	}
	// Window opened up again after being (nearly) closed: tell the Mac
	if (c->state == T_ESTAB && c->adv_wnd < c->mss && tcp_window(c) >= c->mss)
		tcp_ack(c);
}

static void tcp_read_socket(TcpConn *c)
{
	if (c->remote_eof || ring_free(c->rx) == 0)
		return;
	uint16 room = ring_free_contig(c->rx);
	int n = recv(c->sock, (APTR)ring_wptr(c->rx), room, 0);
	if (n > 0) {
		c->rx.len += n;
		c->t_act = now_ticks();
	} else if (n == 0) {
		c->remote_eof = true;
	} else if (nat_errno != EWOULDBLOCK && nat_errno != EINTR) {
		tcp_abort(c, true);
		return;
	}
	tcp_output(c);
}

static void tcp_check_done(TcpConn *c)
{
	if (c->state == T_ESTAB && c->mac_fin && c->fin_acked && c->tx.len == 0)
		tcp_timewait(c);
}

static void handle_tcp(uint32 src_ip, uint32 dst_ip, const uint8 *l4, int l4len)
{
	if (l4len < 20)
		return;
	uint16 sport = get16(l4), dport = get16(l4 + 2);
	uint32 seq = get32(l4 + 4), ack = get32(l4 + 8);
	int doff = (l4[12] >> 4) * 4;
	uint8 flags = l4[13];
	uint16 win = get16(l4 + 14);
	if (doff < 20 || doff > l4len)
		return;
	const uint8 *data = l4 + doff;
	int dlen = l4len - doff;
	(void)src_ip;

	TcpConn *c = tcp_find(sport, dst_ip, dport);
	if (c && c->state != T_TIMEWAIT && (flags & 0x12) == 0x02 && seq + 1 != c->rcv_nxt) {
		// A new SYN for a connection we still hold: the Mac's stack was restarted (an
		// application crashed, Open Transport reloaded) and reuses the port. The old
		// connection is dead on the Mac side; drop it quietly and open the new one.
		tcp_abort(c, false);
		c = NULL;
	}
	if (c && c->state == T_TIMEWAIT) {
		if ((flags & 0x02) && !(flags & 0x10)) {
			c->state = T_FREE;
			c = NULL;
		} else {
			if ((flags & 0x01) || dlen > 0)
				tcp_emit(c->rip, c->rport, c->mport, c->snd_nxt, c->rcv_nxt, 0x10, 0, NULL, 0, 0, false);
			return;
		}
	}
	if (c == NULL) {
		if (flags & 0x04)
			return;
		if ((flags & 0x02) && !(flags & 0x10))
			tcp_open(dst_ip, dport, sport, seq, l4 + 20, doff - 20);
		else
			tcp_rst_for(dst_ip, dport, sport, seq, ack, flags, dlen);
		return;
	}
	if (flags & 0x04) {				// RST from the Mac
		tcp_abort(c, false);
		return;
	}
	c->t_act = now_ticks();

	if (c->state == T_CONNECTING)
		return;						// retransmitted SYN while connecting

	if (c->state == T_SYNACK) {
		if (flags & 0x02) {			// SYN again: our SYN-ACK was lost
			tcp_emit(c->rip, c->rport, c->mport, c->iss, c->rcv_nxt, 0x12, tcp_window(c), NULL, 0, 0, true);
			return;
		}
		if ((flags & 0x10) && ack == c->iss + 1) {
			c->state = T_ESTAB;
			c->snd_una = c->snd_nxt = c->iss + 1;
		} else
			return;
	}

	// c->state == T_ESTAB
	if (flags & 0x10) {
		c->mac_wnd = win;
		uint32 diff = ack - c->snd_una;
		uint32 inflight = c->snd_nxt - c->snd_una;
		if (diff > 0 && diff <= inflight) {
			uint32 acked = diff;
			if (c->fin_sent && ack == c->snd_nxt) {
				c->fin_acked = true;
				acked--;
			}
			ring_drop(c->rx, acked);
			c->snd_una = ack;
			c->rto = TCP_RTO;
			c->t_send = now_ticks();
		}
	}

	if (dlen > 0 || (flags & 0x01)) {
		int32 off = (int32)(c->rcv_nxt - seq);
		if (off < 0 || off > dlen || (off == dlen && dlen > 0 && !(flags & 0x01)) ||
			(dlen == 0 && (flags & 0x01) && off != 0)) {
			// Out of order or entirely old: just restate what we expect
			tcp_ack(c);
		} else {
			data += off;
			dlen -= off;
			int take = dlen;
			if (take > ring_free(c->tx))
				take = ring_free(c->tx);
			if (take > 0) {
				ring_put(c->tx, data, take);
				c->rcv_nxt += take;
			}
			if (take == dlen && (flags & 0x01) && !c->mac_fin) {
				c->mac_fin = true;
				c->rcv_nxt++;
			}
			tcp_ack(c);
		}
	}
	tcp_pump(c);
	if (c->state == T_ESTAB) {
		tcp_output(c);
		tcp_check_done(c);
	}
}

static void tcp_timers(void)
{
	for (int i = 0; i < MAX_TCP; i++) {
		TcpConn *c = &tcp[i];
		switch (c->state) {
			case T_CONNECTING:
				if (older(c->t_start, TCP_CONNECT_TIMEOUT)) {
					tcp_emit(c->rip, c->rport, c->mport, 0, c->rcv_nxt, 0x14, 0, NULL, 0, 0, false);
					tcp_release(c);
					c->state = T_FREE;
				}
				break;
			case T_SYNACK:
				if (older(c->t_send, TICKS)) {
					if (++c->synacks > 5) {
						tcp_abort(c, true);
					} else {
						c->t_send = now_ticks();
						tcp_emit(c->rip, c->rport, c->mport, c->iss, c->rcv_nxt, 0x12, tcp_window(c), NULL, 0, 0, true);
					}
				}
				break;
			case T_ESTAB:
				if (c->snd_nxt != c->snd_una && older(c->t_send, c->rto)) {
					// Go back and resend from the first unacknowledged byte
					c->snd_nxt = c->snd_una;
					c->fin_sent = false;
					c->rto = c->rto < TICKS * 8 ? c->rto * 2 : c->rto;
					c->t_send = now_ticks();
				}
				tcp_output(c);
				tcp_check_done(c);
				if (c->state == T_ESTAB && older(c->t_act, TCP_IDLE_TIMEOUT))
					tcp_abort(c, true);
				break;
			case T_TIMEWAIT:
				if (older(c->t_act, TCP_TIMEWAIT))
					c->state = T_FREE;
				break;
		}
	}
}


// ---------------------------------------------------------------------
//  UDP and DNS
// ---------------------------------------------------------------------

static void udp_forward(uint16 mport, uint32 rip, uint16 rport, const uint8 *data, int len)
{
	if (rip == 0xFFFFFFFFUL || rip == BCAST_IP || (rip >> 28) == 0xE || rip == 0)
		return;
	UdpFlow *f = NULL, *free_slot = NULL, *oldest = NULL;
	ULONG oldest_age = 0;
	for (int i = 0; i < MAX_UDP; i++) {
		UdpFlow *u = &udp[i];
		if (u->sock < 0) {
			if (free_slot == NULL)
				free_slot = u;
			continue;
		}
		if (u->mport == mport && u->rip == rip && u->rport == rport) {
			f = u;
			break;
		}
		ULONG age = now_ticks() - u->t_act;
		if (oldest == NULL || age > oldest_age) {
			oldest = u;
			oldest_age = age;
		}
	}
	if (f == NULL) {
		f = free_slot ? free_slot : oldest;
		if (f->sock >= 0) {
			CloseSocket(f->sock);
			f->sock = -1;
		}
	}
	if (f->sock < 0) {
		f->sock = socket(AF_INET, SOCK_DGRAM, 0);
		f->armed = false;			// its number may still be set in this round's result
		if (f->sock < 0)
			return;
		long on = 1;
		IoctlSocket(f->sock, FIONBIO, &on);
		f->mport = mport;
		f->rip = rip;
		f->rport = rport;
	}
	f->t_act = now_ticks();
	struct sockaddr_in sa;
	memset(&sa, 0, sizeof(sa));
	sa.sin_len = sizeof(sa);
	sa.sin_family = AF_INET;
	sa.sin_port = rport;
	sa.sin_addr.s_addr = host_ip(rip);
	sendto(f->sock, (APTR)data, len, 0, (struct sockaddr *)&sa, sizeof(sa));
}

static void udp_read(UdpFlow *f)
{
	static uint8 buf[1480];
	struct sockaddr_in from;
	socklen_t fl = sizeof(from);
	int n = recvfrom(f->sock, buf, sizeof(buf), 0, (struct sockaddr *)&from, &fl);
	if (n <= 0 || n > 1472)
		return;
	f->t_act = now_ticks();
	send_udp(mac_ip_view(from.sin_addr.s_addr), from.sin_port, MAC_IP, f->mport, buf, n, ether_addr);
}

static bool dns_lookup(const char *name, uint32 *ips, int *count)
{
	for (int i = 0; i < DNS_CACHE; i++)
		if (dns_cache[i].n && !older(dns_cache[i].t, DNS_TTL) && strcmp(dns_cache[i].name, name) == 0) {
			*count = dns_cache[i].n;
			memcpy(ips, dns_cache[i].ip, sizeof(uint32) * dns_cache[i].n);
			return true;
		}
	struct hostent *h = gethostbyname((STRPTR)name);
	if (h == NULL || h->h_addrtype != AF_INET || h->h_addr_list == NULL || h->h_addr_list[0] == NULL)
		return false;
	int n = 0;
	while (n < 4 && h->h_addr_list[n]) {
		uint8 *a = (uint8 *)h->h_addr_list[n];
		ips[n++] = get32(a);
	}
	*count = n;
	if (strlen(name) < sizeof(dns_cache[0].name)) {
		DnsEntry *e = &dns_cache[dns_next];
		dns_next = (dns_next + 1) % DNS_CACHE;
		strcpy(e->name, name);
		memcpy(e->ip, ips, sizeof(uint32) * n);
		e->n = n;
		e->t = now_ticks();
	}
	return true;
}

static void handle_dns(uint16 sport, const uint8 *q, int len)
{
	if (len < 17 || (q[2] & 0x80) || get16(q + 4) != 1)
		return;					// not a plain single-question query
	// Parse the QNAME
	char name[128];
	int np = 0, p = 12;
	while (p < len && q[p]) {
		int l = q[p++];
		if ((l & 0xC0) || p + l > len || np + l + 2 > (int)sizeof(name))
			return;
		if (np)
			name[np++] = '.';
		memcpy(name + np, q + p, l);
		np += l;
		p += l;
	}
	if (p + 5 > len)
		return;
	name[np] = 0;
	uint16 qtype = get16(q + p + 1), qclass = get16(q + p + 3);
	int qend = p + 5;

	static uint8 rsp[512];
	if (qend > 300)
		return;
	memcpy(rsp, q, qend);
	uint8 rcode = 0;
	int answers = 0;
	int rl = qend;
	uint32 ips[4];
	int nips = 0;

	if (qclass == 1 && (qtype == 1 || qtype == 255)) {
		if (dns_lookup(name, ips, &nips)) {
			for (int i = 0; i < nips; i++) {
				uint8 *a = rsp + rl;
				put16(a, 0xC00C);
				put16(a + 2, 1);
				put16(a + 4, 1);
				put32(a + 6, 60);
				put16(a + 10, 4);
				put32(a + 12, ips[i]);
				rl += 16;
				answers++;
			}
		} else
			rcode = 3;
	} else if (qtype == 12)
		rcode = 3;					// reverse lookups: not supported, answer fast
	// other types (AAAA, MX, ...): NOERROR with no data

	put16(rsp + 2, 0x8180 | rcode);
	put16(rsp + 6, answers);
	put16(rsp + 8, 0);
	put16(rsp + 10, 0);
	send_udp(DNS_IP, 53, MAC_IP, sport, rsp, rl, ether_addr);
}


// ---------------------------------------------------------------------
//  DHCP / BOOTP
// ---------------------------------------------------------------------

static void handle_dhcp(const uint8 *d, int len)
{
	if (len < 240 || d[0] != 1 || get32(d + 236) != 0x63825363UL)
		return;
	int type = 0;
	for (int i = 240; i < len && d[i] != 255;) {
		if (d[i] == 0) {
			i++;
			continue;
		}
		if (i + 1 >= len || i + 2 + d[i + 1] > len)
			break;
		if (d[i] == 53 && d[i + 1] == 1)
			type = d[i + 2];
		i += 2 + d[i + 1];
	}
	int reply;
	switch (type) {
		case 0: reply = 0; break;			// plain BOOTP
		case 1: reply = 2; break;			// DISCOVER -> OFFER
		case 3: reply = 5; break;			// REQUEST -> ACK
		case 8: reply = 5; break;			// INFORM -> ACK
		default: return;
	}

	static uint8 r[320];
	memset(r, 0, sizeof(r));
	r[0] = 2;
	r[1] = d[1];
	r[2] = d[2];
	memcpy(r + 4, d + 4, 4);				// xid
	memcpy(r + 10, d + 10, 2);				// flags
	if (type != 8)
		put32(r + 16, MAC_IP);				// yiaddr
	put32(r + 20, GW_IP);					// siaddr
	memcpy(r + 24, d + 24, 4);				// giaddr
	memcpy(r + 28, d + 28, 16);				// chaddr
	put32(r + 236, 0x63825363UL);
	uint8 *o = r + 240;
	if (reply) {
		*o++ = 53; *o++ = 1; *o++ = reply;
	}
	*o++ = 54; *o++ = 4; put32(o, GW_IP); o += 4;			// server id
	if (type != 8) {
		*o++ = 51; *o++ = 4; put32(o, 86400); o += 4;		// lease
		*o++ = 58; *o++ = 4; put32(o, 43200); o += 4;		// T1
		*o++ = 59; *o++ = 4; put32(o, 75600); o += 4;		// T2
	}
	*o++ = 1; *o++ = 4; put32(o, NET_MASK); o += 4;
	*o++ = 3; *o++ = 4; put32(o, GW_IP); o += 4;
	*o++ = 6; *o++ = 4; put32(o, DNS_IP); o += 4;
	*o++ = 28; *o++ = 4; put32(o, BCAST_IP); o += 4;
	*o++ = 255;
	int rl = o - r;
	if (rl < 300)
		rl = 300;
	send_udp(GW_IP, 67, 0xFFFFFFFFUL, 68, r, rl, bcast_mac);
}


// ---------------------------------------------------------------------
//  Frames from the Mac
// ---------------------------------------------------------------------

static void send_arp(uint16 op, const uint8 *dmac, uint32 spa, const uint8 *tha, uint32 tpa, uint16 ether_type)
{
	memcpy(pkt, dmac, 6);
	memcpy(pkt + 6, gw_mac, 6);
	put16(pkt + 12, ether_type);
	uint8 *a = pkt + 14;
	put16(a, 1);
	put16(a + 2, 0x0800);
	a[4] = 6;
	a[5] = 4;
	put16(a + 6, op);
	memcpy(a + 8, gw_mac, 6);
	put32(a + 14, spa);
	memcpy(a + 18, tha, 6);
	put32(a + 24, tpa);
	to_mac(pkt, 42);
}

static void handle_arp(const uint8 *f, int len)
{
	if (len < 42 || get16(f + 14) != 1 || get16(f + 16) != 0x0800 || f[18] != 6 || f[19] != 4)
		return;
	if (get16(f + 20) != 1)
		return;						// only requests
	uint32 tpa = get32(f + 38);
	if (tpa == MAC_IP || tpa == 0 || !same_subnet(tpa, GW_IP))
		return;						// our own address (DAD probe) or not ours to answer
	send_arp(2, f + 22, tpa, f + 22, get32(f + 28), 0x0806);
}

static void handle_rarp(const uint8 *f, int len)
{
	if (len < 42 || get16(f + 20) != 3)
		return;
	if (memcmp(f + 32, ether_addr, 6) != 0)
		return;
	send_arp(4, f + 22, GW_IP, f + 32, MAC_IP, 0x8035);
}

static void handle_ip(const uint8 *ip, int len)
{
	if (len < 20 || (ip[0] >> 4) != 4)
		return;
	int ihl = (ip[0] & 15) * 4;
	int tot = get16(ip + 2);
	if (ihl < 20 || tot < ihl || tot > len)
		return;
	if (get16(ip + 6) & 0x3FFF)
		return;						// fragments are not reassembled
	uint32 src = get32(ip + 12), dst = get32(ip + 16);
	const uint8 *l4 = ip + ihl;
	int l4len = tot - ihl;

	switch (ip[9]) {
		case 1:						// ICMP
			if (l4len >= 8 && l4len <= 1480 && l4[0] == 8 && (dst == GW_IP || dst == DNS_IP)) {
				uint8 *t = pkt + 34;
				memcpy(t, l4, l4len);
				t[0] = 0;
				put16(t + 2, 0);
				put16(t + 2, csum_fin(csum_acc(0, t, l4len)));
				finish_ip(1, dst, src, l4len, ether_addr);
			}
			break;

		case 17:					// UDP
			if (l4len >= 8) {
				uint16 sport = get16(l4), dport = get16(l4 + 2);
				int ulen = get16(l4 + 4);
				if (ulen < 8 || ulen > l4len)
					break;
				if (dport == 67)
					handle_dhcp(l4 + 8, ulen - 8);
				else if (dst == DNS_IP && dport == 53)
					handle_dns(sport, l4 + 8, ulen - 8);
				else
					udp_forward(sport, dst, dport, l4 + 8, ulen - 8);
			}
			break;

		case 6:						// TCP
			if (dst != DNS_IP && dst != 0xFFFFFFFFUL && dst != BCAST_IP && (dst >> 28) != 0xE)
				handle_tcp(src, dst, l4, l4len);
			break;
	}
}

static void handle_frame(const uint8 *f, int len)
{
	if (len < 14)
		return;
	switch (get16(f + 12)) {
		case 0x0800: handle_ip(f + 14, len - 14); break;
		case 0x0806: handle_arp(f, len); break;
		case 0x8035: handle_rarp(f, len); break;
	}
}


// ---------------------------------------------------------------------
//  Worker process
// ---------------------------------------------------------------------

#ifdef AMITOSH_VIDLOG
// Self-test ("nattest" pref): queues synthetic frames as if the Mac had sent
// them; the replies are logged by to_mac(). Runs in the worker's context.
static void st_push(const uint8 *f, int len)
{
	ULONG next = (tx_head + 1) % TX_FRAMES;
	if (next == tx_tail) return;
	memcpy(tx_ring[tx_head].data, f, len);
	tx_ring[tx_head].len = len;
	tx_head = next;
}

static int st_ip(uint8 *b, uint8 proto, uint32 src, uint32 dst, int l4len, const uint8 *dmac)
{
	memcpy(b, dmac, 6);
	memcpy(b + 6, mac_mac, 6);
	put16(b + 12, 0x0800);
	uint8 *ip = b + 14;
	ip[0] = 0x45; ip[1] = 0;
	put16(ip + 2, 20 + l4len);
	put16(ip + 4, 77); put16(ip + 6, 0);
	ip[8] = 64; ip[9] = proto;
	put16(ip + 10, 0);
	put32(ip + 12, src); put32(ip + 16, dst);
	put16(ip + 10, csum_fin(csum_acc(0, ip, 20)));
	return 34 + 20 * 0 + l4len;
}

static void st_udp(uint32 dst, uint16 sport, uint16 dport, const uint8 *d, int n, const uint8 *dmac, uint32 src)
{
	static uint8 b[700];
	uint8 *u = b + 34;
	put16(u, sport); put16(u + 2, dport); put16(u + 4, 8 + n); put16(u + 6, 0);
	memcpy(u + 8, d, n);
	uint16 c = l4_csum(17, src, dst, u, 8 + n);
	put16(u + 6, c ? c : 0xffff);
	st_push(b, st_ip(b, 17, src, dst, 8 + n, dmac));
}

static void st_tcp(uint32 dst, uint16 sport, uint16 dport, uint32 seq, uint32 ack, uint8 flags, const uint8 *d = NULL, int n = 0)
{
	static uint8 b[1200];
	uint8 *t = b + 34;
	int hl = (flags & 0x02) ? 24 : 20;
	put16(t, sport); put16(t + 2, dport); put32(t + 4, seq); put32(t + 8, ack);
	t[12] = hl << 2; t[13] = flags; put16(t + 14, 4096); put16(t + 16, 0); put16(t + 18, 0);
	if (hl == 24) { t[20] = 2; t[21] = 4; put16(t + 22, 1460); }
	if (n) memcpy(t + hl, d, n);
	put16(t + 16, l4_csum(6, MAC_IP, dst, t, hl + n));
	st_push(b, st_ip(b, 6, MAC_IP, dst, hl + n, gw_mac));
}

// Test 6 state: a real HTTP request to whatever the DNS test resolved
static uint32 st_ip6 = 0, st_rseq = 0, st_myseq = 2000;
static int st_phase = 0, st_bytes = 0;
static void st_rx(const uint8 *f, int len)
{
	if (len < 42 || get16(f + 12) != 0x0800)
		return;
	const uint8 *ip = f + 14;
	if (ip[9] == 17 && get16(ip + 20) == 53 && get16(ip + 22) == 5353 && st_phase == 0) {
		uint32 a = get32(f + len - 4);			// last record's rdata (A record)
		if (get16(f + len - 10) == 1 || a) {
			st_ip6 = a;
			st_phase = 1;
			NLOG("NAT test 6: HTTP GET via TCP to %lx:80\n", (long)a);
			st_tcp(a, 4001, 80, st_myseq, 0, 0x02);
		}
		return;
	}
	if (ip[9] != 6 || get32(ip + 12) != st_ip6 || get16(ip + 22) != 4001)
		return;
	const uint8 *t = ip + 20;
	uint8 fl = t[13];
	int hl = (t[12] >> 4) * 4;
	int dlen = get16(ip + 2) - 20 - hl;
	if (st_phase == 1 && (fl & 0x12) == 0x12) {
		static const uint8 req[] = "GET / HTTP/1.0\r\nHost: aminet.net\r\n\r\n";
		st_rseq = get32(t + 4) + 1;
		st_myseq++;
		st_phase = 2;
		NLOG("NAT test 6: connected, sending request\n");
		st_tcp(st_ip6, 4001, 80, st_myseq, st_rseq, 0x18, req, sizeof(req) - 1);
		st_myseq += sizeof(req) - 1;
	} else if (st_phase == 2 && dlen > 0) {
		if (get32(t + 4) == st_rseq) {
			if (st_bytes == 0)
				NLOG("NAT test 6: first data: %.20s\n", (const char *)(t + hl));
			st_rseq += dlen;
			st_bytes += dlen;
			st_tcp(st_ip6, 4001, 80, st_myseq, st_rseq, 0x10);
			NLOG("NAT test 6: received %ld bytes total\n", (long)st_bytes);
		}
	} else if (fl & 0x05) {
		NLOG("NAT test 6: remote closed, %ld bytes\n", (long)st_bytes);
		if (fl & 1) { st_rseq++; st_tcp(st_ip6, 4001, 80, st_myseq, st_rseq, 0x11); }
		st_phase = 3;
	}
}

static void nat_selftest(void)
{
	NLOG("NAT selftest start\n");
	static uint8 dh[300];
	memset(dh, 0, sizeof(dh));
	dh[0] = 1; dh[1] = 1; dh[2] = 6; put32(dh + 4, 0x1234);
	memcpy(dh + 28, mac_mac, 6);
	put32(dh + 236, 0x63825363UL);
	dh[240] = 53; dh[241] = 1; dh[242] = 1; dh[243] = 255;
	NLOG("NAT test 1: DHCP discover\n");
	st_udp(0xFFFFFFFFUL, 68, 67, dh, 244, bcast_mac, 0);

	NLOG("NAT test 2: ARP who-has 10.0.2.2\n");
	{
		static uint8 a[60]; memset(a, 0, 60);
		memcpy(a, bcast_mac, 6); memcpy(a + 6, mac_mac, 6); put16(a + 12, 0x0806);
		put16(a + 14, 1); put16(a + 16, 0x0800); a[18] = 6; a[19] = 4; put16(a + 20, 1);
		memcpy(a + 22, mac_mac, 6); put32(a + 28, MAC_IP); put32(a + 38, GW_IP);
		st_push(a, 60);
	}

	NLOG("NAT test 3: ping gateway\n");
	{
		static uint8 b[100]; uint8 *i = b + 34;
		i[0] = 8; i[1] = 0; put16(i + 2, 0); put16(i + 4, 1); put16(i + 6, 1);
		memset(i + 8, 0x41, 16);
		put16(i + 2, csum_fin(csum_acc(0, i, 24)));
		st_push(b, st_ip(b, 1, MAC_IP, GW_IP, 24, gw_mac));
	}

	NLOG("NAT test 4: DNS aminet.net\n");
	{
		static const uint8 q[] = { 0x12,0x34, 1,0, 0,1, 0,0, 0,0, 0,0,
			6,'a','m','i','n','e','t', 3,'n','e','t', 0, 0,1, 0,1 };
		st_udp(DNS_IP, 5353, 53, q, sizeof(q), gw_mac, MAC_IP);
	}

	NLOG("NAT test 5: TCP SYN to amiagent 10.0.2.2:7846\n");
	st_tcp(GW_IP, 4000, 7846, 1000, 0, 0x02);
}
#endif

// Drop every connection and flow (the Mac's stack that owned them is gone). No RST:
// the new stack instance would not know them anyway.
static void nat_drop_all(void)
{
	int n = 0;
	for (int i = 0; i < MAX_TCP; i++)
		if (tcp[i].state != T_FREE) {
			if (tcp[i].state != T_TIMEWAIT)
				n++;
			tcp_abort(&tcp[i], false);
		}
	for (int i = 0; i < MAX_UDP; i++)
		if (udp[i].sock >= 0) {
			CloseSocket(udp[i].sock);
			udp[i].sock = -1;
		}
	if (n)
		mlog("NAT: Mac TCP/IP restarted, %ld old connections closed", (long)n);
}

// Build the WaitSelect() sets; only sockets put in here may be tested afterwards
static int nat_fdsets(fd_set *rf, fd_set *wf, bool *active)
{
	FD_ZERO(rf);
	FD_ZERO(wf);
	int maxfd = -1;
	*active = false;
	for (int i = 0; i < MAX_UDP; i++) {
		udp[i].armed = false;
		if (udp[i].sock >= 0 && udp[i].sock < FD_SETSIZE) {
			FD_SET(udp[i].sock, rf);
			udp[i].armed = true;
			if (udp[i].sock > maxfd)
				maxfd = udp[i].sock;
			*active = true;
		}
	}
	for (int i = 0; i < MAX_TCP; i++) {
		TcpConn *c = &tcp[i];
		c->armed = false;
		if (c->state == T_FREE || c->state == T_TIMEWAIT)
			continue;
		*active = true;
		if (c->sock < 0 || c->sock >= FD_SETSIZE)
			continue;
		c->armed = true;
		if (c->sock > maxfd)
			maxfd = c->sock;
		if (c->state == T_CONNECTING) {
			FD_SET(c->sock, wf);
		} else {
			if (!c->remote_eof && ring_free(c->rx) > 0)
				FD_SET(c->sock, rf);
			if (c->tx.len > 0)
				FD_SET(c->sock, wf);
		}
	}
	return maxfd;
}

// One round of work after WaitSelect(): frames from the Mac, then the sockets.
// A socket opened or closed while the frames were handled is not armed: its
// number may be one the sets still report for an earlier socket.
static void nat_service(fd_set *rf, fd_set *wf)
{
	// Frames from the Mac. A reset requested meanwhile comes first: the frames
	// behind it are from the new stack instance.
	while (reset_req != reset_done || tx_tail != tx_head) {
		if (reset_req != reset_done) {
			reset_done = reset_req;
			nat_drop_all();
			continue;
		}
		Frame *f = &tx_ring[tx_tail];
		if (f->len <= FRAME_MAX)
			handle_frame(f->data, f->len);
		tx_tail = (tx_tail + 1) % TX_FRAMES;
		flush_irq();
	}

	// Sockets
	for (int i = 0; i < MAX_UDP; i++)
		if (udp[i].sock >= 0) {
			if (udp[i].armed && FD_ISSET(udp[i].sock, rf))
				udp_read(&udp[i]);
			else if (older(udp[i].t_act, UDP_IDLE_TIMEOUT)) {
				CloseSocket(udp[i].sock);
				udp[i].sock = -1;
			}
		}
	for (int i = 0; i < MAX_TCP; i++) {
		TcpConn *c = &tcp[i];
		if (!c->armed)
			continue;
		if (c->state == T_CONNECTING) {
			if (FD_ISSET(c->sock, wf) || FD_ISSET(c->sock, rf)) {
				int err = 0;
				socklen_t el = sizeof(err);
				if (getsockopt(c->sock, SOL_SOCKET, SO_ERROR, &err, &el) < 0)
					err = 1;
				if (err == 0) {
					tcp_connected(c);
				} else {
					tcp_emit(c->rip, c->rport, c->mport, 0, c->rcv_nxt, 0x14, 0, NULL, 0, 0, false);
					tcp_release(c);
					c->state = T_FREE;
				}
			}
		} else if (c->state == T_SYNACK || c->state == T_ESTAB) {
			if (FD_ISSET(c->sock, rf))
				tcp_read_socket(c);
			if (c->state != T_FREE && c->sock >= 0 && FD_ISSET(c->sock, wf))
				tcp_pump(c);
			if (c->state == T_ESTAB) {
				tcp_output(c);
				tcp_check_done(c);
			}
		}
	}
	tcp_timers();
	flush_irq();
}

// Worker stack: the lowest STACK_GUARD bytes are filled with a pattern at the start
// and checked every round, so an overflow is one ERROR line instead of silent damage.
static uint8 *stack_low = NULL;
static ULONG stack_size = 0;

static void stack_mark(void)
{
	struct Task *t = FindTask(NULL);
	stack_low = (uint8 *)t->tc_SPLower;
	stack_size = (uint8 *)t->tc_SPUpper - stack_low;
	uint8 here;
	uint8 *limit = &here - 1024;
	for (uint8 *p = stack_low; p < limit; p++)
		*p = 0xA5;
}

static bool stack_guard_ok(void)
{
	for (int i = 0; i < STACK_GUARD; i++)
		if (stack_low[i] != 0xA5)
			return false;
	return true;
}

static ULONG stack_used(void)
{
	ULONG i = 0;
	while (i < stack_size && stack_low[i] == 0xA5)
		i++;
	return stack_size - i;
}

static void nat_loop(ULONG wake)
{
	fd_set rf, wf;
	struct timeval tv;
	bool stack_warned = false;
#ifdef AMITOSH_VIDLOG
	if (PrefsFindInt32("nattest"))
		nat_selftest();
#endif
	for (;;) {
		bool active;
		int maxfd = nat_fdsets(&rf, &wf, &active);
		tv.tv_secs = active ? 0 : 1;
		tv.tv_micro = active ? 100000 : 0;
		ULONG sigs = wake | SIGBREAKF_CTRL_C;
		int n = WaitSelect(maxfd + 1, &rf, &wf, NULL, &tv, &sigs);
		if (sigs & SIGBREAKF_CTRL_C)
			break;
		if (n <= 0) {				// timeout, a signal or an error: no socket is ready
			FD_ZERO(&rf);
			FD_ZERO(&wf);
			if (n < 0)
				Delay(1);
		}
		nat_service(&rf, &wf);
		if (!stack_warned && !stack_guard_ok()) {
			stack_warned = true;
			NAT_ERR(E_STACK, "ERROR NAT: worker stack overflow (%ld bytes)", (long)stack_size);
		}
	}
}

static void nat_main(void)
{
	nat_error = true;
	stack_mark();
	BYTE sigbit = AllocSignal(-1);
	if (sigbit >= 0) {
		SocketBase = OpenLibrary((STRPTR)"bsdsocket.library", 4);
		if (SocketBase) {
			SocketBaseTags(SBTM_SETVAL(SBTC_ERRNOLONGPTR), (ULONG)&nat_errno, TAG_END);
			for (int i = 0; i < MAX_UDP; i++)
				udp[i].sock = -1;
			for (int i = 0; i < MAX_TCP; i++) {
				tcp[i].state = T_FREE;
				tcp[i].sock = -1;
			}
			ULONG wake = 1UL << sigbit;
			wake_mask = wake;
			worker_task = FindTask(NULL);
			nat_error = false;
			Signal(MainTask, SIGF_SINGLE);

			nat_loop(wake);

			worker_task = NULL;
			for (int i = 0; i < MAX_UDP; i++)
				if (udp[i].sock >= 0)
					CloseSocket(udp[i].sock);
			for (int i = 0; i < MAX_TCP; i++)
				tcp_release(&tcp[i]);
			CloseLibrary(SocketBase);
			SocketBase = NULL;
			mlog("NAT: worker stack used %ld of %ld bytes", (long)stack_used(), (long)stack_size);
		}
		FreeSignal(sigbit);
	}
	worker_task = NULL;
	Forbid();
	Signal(MainTask, SIGF_SINGLE);		// also reached when initialisation failed
}


// ---------------------------------------------------------------------
//  Driver entry points (emulator task)
// ---------------------------------------------------------------------

bool nat_init(void)
{
	rx_ring = (Frame *)AllocVec(sizeof(Frame) * RX_FRAMES, MEMF_PUBLIC | MEMF_CLEAR);
	tx_ring = (Frame *)AllocVec(sizeof(Frame) * TX_FRAMES, MEMF_PUBLIC | MEMF_CLEAR);
	if (rx_ring == NULL || tx_ring == NULL)
		goto fail;
	rx_head = rx_tail = tx_head = tx_tail = 0;
	num_handlers = 0;
	reset_req = reset_done = 0;
	memset(err_count, 0, sizeof(err_count));
	memset(tcp, 0, sizeof(tcp));
	memset(dns_cache, 0, sizeof(dns_cache));
	memcpy(ether_addr, mac_mac, 6);

	SetSignal(0, SIGF_SINGLE);
	nat_proc = CreateNewProcTags(
		NP_Entry, (ULONG)nat_main,
		NP_Name, (ULONG)"Amitosh NAT Task",
		NP_Priority, 1,
		NP_StackSize, NAT_STACK,
		TAG_END
	);
	if (nat_proc == NULL)
		goto fail;
	Wait(SIGF_SINGLE);
	if (nat_error) {
		nat_proc = NULL;
		WarningAlert("Built-in networking needs a running TCP/IP stack (bsdsocket.library). Networking is disabled.");
		goto fail;
	}
	return true;

fail:
	if (rx_ring) {
		FreeVec(rx_ring);
		rx_ring = NULL;
	}
	if (tx_ring) {
		FreeVec(tx_ring);
		tx_ring = NULL;
	}
	return false;
}

void nat_exit(void)
{
	if (nat_proc) {
		SetSignal(0, SIGF_SINGLE);
		Signal(&nat_proc->pr_Task, SIGBREAKF_CTRL_C);
		Wait(SIGF_SINGLE);
		nat_proc = NULL;
	}
	if (rx_ring) {
		FreeVec(rx_ring);
		rx_ring = NULL;
	}
	if (tx_ring) {
		FreeVec(tx_ring);
		tx_ring = NULL;
	}
}

// The Mac's TCP/IP stack changed (IP handler attached, replaced or detached):
// have the worker drop the connections of the old instance
static void request_reset(void)
{
	reset_req++;
	if (worker_task)
		Signal((struct Task *)worker_task, wake_mask);
}

void nat_reset(void)
{
	num_handlers = 0;
	request_reset();
}

int16 nat_add_multicast(uint32 pb)
{
	(void)pb;
	return noErr;
}

int16 nat_del_multicast(uint32 pb)
{
	(void)pb;
	return noErr;
}

int16 nat_attach_ph(uint16 type, uint32 handler)
{
	if (type == 0x0800)
		request_reset();
	for (int i = 0; i < num_handlers; i++)
		if (handlers[i].type == type) {
			// Attached twice without a detach: the first owner went away without
			// cleaning up (crashed or unloaded). Its handler may be freed code, so
			// never call it again; the newest owner gets the frames.
			NAT_ERR(E_ATTACH, "WARNING NAT: protocol %04lx attached again (handler %08lx, was %08lx), replaced",
				(long)type, (long)handler, (long)handlers[i].handler);
			handlers[i].handler = handler;
			return noErr;
		}
	if (num_handlers >= MAX_HANDLERS)
		return lapProtErr;
	handlers[num_handlers].type = type;
	handlers[num_handlers].handler = handler;
	num_handlers++;
	return noErr;
}

int16 nat_detach_ph(uint16 type)
{
	for (int i = 0; i < num_handlers; i++)
		if (handlers[i].type == type) {
			handlers[i] = handlers[--num_handlers];
			if (type == 0x0800)
				request_reset();
			return noErr;
		}
	return lapProtErr;
}

// Copy the frame out of the Mac's WDS and hand it to the worker. Completes
// immediately; a frame is dropped when the worker is far behind. The WDS is
// the Mac's: a frame longer than a ring slot is refused, never copied.
int16 nat_write(uint32 wds)
{
	ULONG head = tx_head;
	ULONG next = (head + 1) % TX_FRAMES;
	if (next != tx_tail) {
		Frame *f = &tx_ring[head];
		int len = ether_wds_to_buffer(wds, f->data, FRAME_MAX);
		if (len < 14) {
			NAT_ERR(E_WDS, "ERROR NAT: Mac frame %s (WDS %08lx), dropped",
				len < 0 ? "longer than 1514 bytes" : "shorter than 14 bytes", (long)wds);
			return eLenErr;
		}
		f->len = len;
		tx_head = next;
		if (worker_task)
			Signal((struct Task *)worker_task, wake_mask);
	}
	return noErr;
}

// Run on the emulator task: deliver queued frames to the Mac's protocol handlers
void nat_interrupt(void)
{
	while (rx_tail != rx_head) {
		Frame *f = &rx_ring[rx_tail];
		uint16 type = get16(f->data + 12);
		uint32 handler = 0;
		if (f->len < 14 || f->len > FRAME_MAX) {
			NAT_ERR(E_RXLEN, "ERROR NAT: bad frame length %ld in receive ring, dropped", (long)f->len);
		} else {
			for (int i = 0; i < num_handlers; i++)
				if (handlers[i].type == type)
					handler = handlers[i].handler;
		}
		if (handler && ether_data) {
			Host2Mac_memcpy(ether_data + ed_RHA, f->data, 14);
			M68kRegisters r;
			r.d[0] = type;
			r.d[1] = f->len - 14;						// length behind the header
			r.a[0] = Host2MacAddr(f->data + 14);		// packet (Mac address = host address here)
			r.a[3] = ether_data + ed_RHA + 14;			// behind the header in the RHA
			r.a[4] = ether_data + ed_ReadPacket;
			Execute68k(handler, &r);
		}
		rx_tail = (rx_tail + 1) % RX_FRAMES;
	}
}
