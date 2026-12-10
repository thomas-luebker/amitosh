// Host test of the real src/basilisk/AmigaOS/ether_nat.cpp ("ether nat") on
// tests/shim/nat: simulated sockets, a fake clock, and a small Mac TCP stack on
// the other side of the virtual Ethernet. Build it with -fsanitize=address: the
// point is that nothing the Mac sends, and nothing the network sends, makes the
// NAT write outside its buffers or close a socket twice.
//
// Covered: stream integrity under loss and small windows with many connections;
// an over-long WDS (the Mac's write descriptor); the 8 bytes a protocol handler
// may read into the RHA; a SYN reusing the ports of a live connection (the Mac's
// stack restarted); the IP handler attached twice (crashed owner); a full
// connection table; a socket number reused within one WaitSelect() round; fuzzed
// frames.

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

#include "../src/basilisk/AmigaOS/ether_nat.cpp"

#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

// ---------------------------------------------------------------------
//  Amiga / emulator side of the shim
// ---------------------------------------------------------------------

uint8 mac_mem[MAC_MEM_SIZE];
uint8 ether_addr[6];
uint32 ether_data;
struct Task *MainTask;
struct Process sim_proc;
static struct Task sim_task;

static uint8 *handle_base[4096];
static unsigned handle_next;

uint8 *Mac2HostAddr(uint32 a)
{
	if (a & 0x80000000UL)
		return handle_base[(a >> 16) & 0xfff] + (a & 0xffff);
	CHECK(a < MAC_MEM_SIZE);
	return mac_mem + a;
}

uint32 Host2MacAddr(uint8 *p)
{
	unsigned i = handle_next++ % 4096;
	handle_base[i] = p;
	return 0x80000000UL | (i << 16);
}

static void mac_range(uint32 a, size_t n)
{
	if (!(a & 0x80000000UL))
		CHECK(a + n <= MAC_MEM_SIZE);
}

uint32 ReadMacInt16(uint32 a) { mac_range(a, 2); uint8 *p = Mac2HostAddr(a); return p[0] << 8 | p[1]; }
uint32 ReadMacInt32(uint32 a) { return ReadMacInt16(a) << 16 | ReadMacInt16(a + 2); }
void WriteMacInt16(uint32 a, uint32 v) { mac_range(a, 2); uint8 *p = Mac2HostAddr(a); p[0] = v >> 8; p[1] = v; }
void WriteMacInt32(uint32 a, uint32 v) { WriteMacInt16(a, v >> 16); WriteMacInt16(a + 2, v); }
void *Mac2Host_memcpy(void *d, uint32 s, size_t n) { mac_range(s, n); return memcpy(d, Mac2HostAddr(s), n); }
void *Host2Mac_memcpy(uint32 d, const void *s, size_t n) { mac_range(d, n); return memcpy(Mac2HostAddr(d), s, n); }

void TriggerInterrupt(void) {}
void SetInterruptFlag(uint32) {}
void WarningAlert(const char *) {}
int32 PrefsFindInt32(const char *) { return 0; }

static int allocs;
void *AllocVec(ULONG size, ULONG flags) { allocs++; void *p = malloc(size); if (flags & MEMF_CLEAR) memset(p, 0, size); return p; }
void FreeVec(void *p) { if (p) { allocs--; free(p); } }
BYTE AllocSignal(LONG) { return 16; }
void FreeSignal(LONG) {}
struct Library *OpenLibrary(const char *, ULONG) { static struct Library l; return &l; }
void CloseLibrary(struct Library *) {}
struct Task *FindTask(const char *) { return &sim_task; }
void Signal(struct Task *, ULONG) {}
ULONG Wait(ULONG s) { return s; }
ULONG SetSignal(ULONG, ULONG) { return 0; }
void Forbid(void) {}
void Delay(LONG) {}

static ULONG clock_ticks = 1000;
void DateStamp(struct DateStamp *ds)
{
	ds->ds_Days = clock_ticks / (24 * 60 * 60 * TICKS);
	ULONG r = clock_ticks % (24 * 60 * 60 * TICKS);
	ds->ds_Minute = r / (60 * TICKS);
	ds->ds_Tick = r % (60 * TICKS);
}

static int log_errors, log_warnings, log_lines;
static char last_log[300];
extern "C" void mlog(const char *fmt, ...)
{
	va_list a;
	va_start(a, fmt);
	vsnprintf(last_log, sizeof(last_log), fmt, a);
	va_end(a);
	log_lines++;
	if (!strncmp(last_log, "ERROR", 5))
		log_errors++;
	if (!strncmp(last_log, "WARNING", 7))
		log_warnings++;
	if (getenv("NAT_TEST_VERBOSE"))
		printf("  log: %s\n", last_log);
}

// ---------------------------------------------------------------------
//  Simulated sockets (the Amiga's TCP/IP stack and the servers behind it)
// ---------------------------------------------------------------------

struct SimSock {
	bool used, stream, connected, fail_connect;
	int connect_delay;					// rounds until a connect completes
	uint32 rip;
	uint16 rport;
	std::string to_nat;					// server -> NAT
	size_t to_nat_off;
	bool server_eof;
	std::string from_nat;				// NAT -> server
	int recv_chunk, send_room;
	int k;								// server id: which byte pattern
};
static SimSock ss[64];
static int open_socks, double_closes;
static size_t server_bytes = 60000;
static int next_k;

static uint8 pattern(int k, size_t i) { return (uint8)(i * 7 + k * 13 + (i >> 8)); }

static SimSock *sk(int s)
{
	CHECK(s >= 0 && s < 64 && ss[s].used);
	return &ss[s];
}

int sim_socket(int, int type, int)
{
	for (int i = 0; i < 64; i++)
		if (!ss[i].used) {
			ss[i] = SimSock();
			ss[i].used = true;
			ss[i].stream = type == SOCK_STREAM;
			ss[i].recv_chunk = 1460;
			ss[i].send_room = -1;
			open_socks++;
			return i;
		}
	nat_errno = EMFILE;
	return -1;
}

LONG CloseSocket(LONG s)
{
	if (s < 0 || s >= 64 || !ss[s].used) {
		double_closes++;
		return -1;
	}
	ss[s].used = false;
	open_socks--;
	return 0;
}

LONG IoctlSocket(LONG s, ULONG, void *) { sk(s); return 0; }
LONG WaitSelect(LONG, fd_set *, fd_set *, fd_set *, struct timeval *, ULONG *) { return 0; }

int sim_connect(int s, const struct sockaddr *sa, socklen_t)
{
	SimSock *p = sk(s);
	const struct sockaddr_in *in = (const struct sockaddr_in *)sa;
	p->rip = in->sin_addr.s_addr;
	p->rport = in->sin_port;
	p->k = next_k++;
	p->connect_delay = 2;
	p->to_nat.resize(server_bytes);
	for (size_t i = 0; i < server_bytes; i++)
		p->to_nat[i] = pattern(p->k, i);
	nat_errno = EINPROGRESS;
	return -1;
}

ssize_t sim_send(int s, const void *b, size_t n, int)
{
	SimSock *p = sk(s);
	if (!p->connected) {
		nat_errno = ENOTCONN;
		return -1;
	}
	if (p->send_room >= 0 && n > (size_t)p->send_room)
		n = p->send_room;
	if (n == 0) {
		nat_errno = EWOULDBLOCK;
		return -1;
	}
	p->from_nat.append((const char *)b, n);
	return n;
}

ssize_t sim_recv(int s, void *b, size_t n, int)
{
	SimSock *p = sk(s);
	CHECK(p->connected);
	size_t left = p->to_nat.size() - p->to_nat_off;
	if (left == 0) {
		if (p->server_eof || p->to_nat.size() > 0)
			return 0;
		nat_errno = EWOULDBLOCK;
		return -1;
	}
	if (n > left) n = left;
	if (n > (size_t)p->recv_chunk) n = p->recv_chunk;
	memcpy(b, p->to_nat.data() + p->to_nat_off, n);
	p->to_nat_off += n;
	return n;
}

ssize_t sim_sendto(int s, const void *, size_t n, int, const struct sockaddr *, socklen_t) { sk(s); return n; }
ssize_t sim_recvfrom(int s, void *, size_t, int, struct sockaddr *, socklen_t *) { sk(s); nat_errno = EWOULDBLOCK; return -1; }
int sim_shutdown(int s, int) { sk(s); return 0; }

int sim_getsockopt(int s, int, int, void *v, socklen_t *)
{
	SimSock *p = sk(s);
	*(int *)v = p->fail_connect ? ECONNREFUSED : 0;	// 0 also while still in progress, like BSD
	return 0;
}

struct hostent *sim_gethostbyname(const char *)
{
	static uint8 a[4] = {93, 184, 216, 34};
	static char *list[2] = {(char *)a, NULL};
	static struct hostent h;
	h.h_addrtype = AF_INET;
	h.h_length = 4;
	h.h_addr_list = list;
	return &h;
}

// One WaitSelect() as the stack would answer it: only what is in the sets
static void sim_select(fd_set *rf, fd_set *wf)
{
	for (int i = 0; i < 64; i++) {
		SimSock *p = &ss[i];
		bool want_r = FD_ISSET(i, rf), want_w = FD_ISSET(i, wf);
		FD_CLR(i, rf);
		FD_CLR(i, wf);
		if (!p->used || !p->stream)
			continue;
		if (!p->connected && p->connect_delay > 0 && --p->connect_delay == 0 && !p->fail_connect)
			p->connected = true;
		if (want_w && (p->connected || (p->fail_connect && p->connect_delay == 0)))
			FD_SET(i, wf);
		if (want_r && p->connected)
			FD_SET(i, rf);
	}
}

// ---------------------------------------------------------------------
//  The Mac: a small TCP client behind the driver
// ---------------------------------------------------------------------

enum {M_SYNSENT, M_ESTAB, M_DONE, M_RESET};
struct MacConn {
	int state;
	uint16 lport, rport;
	uint32 rip, iss, snd_nxt, snd_una, irs, rcv_nxt;
	size_t got;
	int k;								// which server pattern (from the first data)
	bool fin_rcvd, fin_sent, synack_seen;
	ULONG t_sent;
	uint16 wnd;
	int bad_data;
};
static std::vector<MacConn> mc;
static int drop_to_nat_pct, drop_to_mac_pct;
static unsigned rnd_state = 12345;
static unsigned rnd(void) { rnd_state = rnd_state * 1103515245 + 12345; return (rnd_state >> 16) & 0x7fff; }
static bool small_windows;
static int frames_to_mac, rha_overruns, handler_calls[2];
static uint32 handler_addr[2] = {0x1000, 0x2000};

static const uint32 WDS = 0x8000, FRAMEBUF = 0x9000;

// Put a frame into Mac RAM and hand it over as the driver's write would: a WDS of two entries
static int16 mac_send_frame(const uint8 *f, int len, bool lossy = true)
{
	if (lossy && drop_to_nat_pct && (int)(rnd() % 100) < drop_to_nat_pct)
		return 0;
	memcpy(mac_mem + FRAMEBUF, f, len);
	WriteMacInt16(WDS, 14);
	WriteMacInt32(WDS + 2, FRAMEBUF);
	WriteMacInt16(WDS + 6, len - 14);
	WriteMacInt32(WDS + 8, FRAMEBUF + 14);
	WriteMacInt16(WDS + 12, 0);
	return nat_write(WDS);
}

static void mac_tcp(MacConn &c, uint32 seq, uint32 ack, uint8 flags, const uint8 *d = NULL, int n = 0, uint16 wnd = 0xffff)
{
	static uint8 b[1600];
	memset(b, 0, sizeof(b));
	memcpy(b, gw_mac, 6);
	memcpy(b + 6, mac_mac, 6);
	put16(b + 12, 0x0800);
	uint8 *ip = b + 14, *t = b + 34;
	int hl = (flags & 0x02) ? 24 : 20;
	put16(t, c.lport); put16(t + 2, c.rport); put32(t + 4, seq); put32(t + 8, ack);
	t[12] = hl << 2; t[13] = flags; put16(t + 14, wnd == 0xffff ? c.wnd : wnd);
	if (hl == 24) { t[20] = 2; t[21] = 4; put16(t + 22, 1460); }
	if (n) memcpy(t + hl, d, n);
	put16(t + 16, l4_csum(6, MAC_IP, c.rip, t, hl + n));
	ip[0] = 0x45; put16(ip + 2, 20 + hl + n); ip[8] = 64; ip[9] = 6;
	put32(ip + 12, MAC_IP); put32(ip + 16, c.rip);
	put16(ip + 10, csum_fin(csum_acc(0, ip, 20)));
	mac_send_frame(b, 34 + hl + n);
}

static MacConn &mac_open(uint16 lport, uint32 rip = 0x5DB8D822UL, uint16 rport = 443)
{
	MacConn c;
	memset(&c, 0, sizeof(c));
	c.state = M_SYNSENT;
	c.lport = lport; c.rport = rport; c.rip = rip;
	c.iss = 0x10000u * lport + rnd();
	c.snd_una = c.iss;
	c.snd_nxt = c.iss + 1;
	c.wnd = 8192;
	c.k = -1;
	c.t_sent = clock_ticks;
	mc.push_back(c);
	mac_tcp(mc.back(), c.iss, 0, 0x02);
	return mc.back();
}

static const char request[] = "GET / HTTP/1.0\r\nHost: www.google.com\r\n\r\n";

static void mac_segment(const uint8 *ip, int len)
{
	CHECK(csum_fin(csum_acc(0, ip, 20)) == 0);
	int tot = get16(ip + 2);
	CHECK(tot <= len);
	const uint8 *t = ip + 20;
	int tl = tot - 20;
	CHECK(l4_csum(6, get32(ip + 12), get32(ip + 16), t, tl) == 0);
	uint16 sport = get16(t), dport = get16(t + 2);
	uint32 seq = get32(t + 4), ack = get32(t + 8);
	uint8 fl = t[13];
	int hl = (t[12] >> 4) * 4;
	const uint8 *d = t + hl;
	int dl = tl - hl;
	CHECK(dl >= 0 && dl <= 1460);
	MacConn *c = NULL;
	for (size_t i = 0; i < mc.size(); i++)
		if (mc[i].lport == dport && mc[i].rport == sport && mc[i].rip == get32(ip + 12) && mc[i].state != M_RESET)
			c = &mc[i];
	if (c == NULL)
		return;
	if (fl & 0x04) {
		c->state = M_RESET;
		return;
	}
	if (c->state == M_SYNSENT) {
		if ((fl & 0x12) == 0x12 && ack == c->iss + 1) {
			c->synack_seen = true;
			c->irs = seq;
			c->rcv_nxt = seq + 1;
			c->snd_una = ack;
			c->state = M_ESTAB;
			mac_tcp(*c, c->snd_nxt, c->rcv_nxt, 0x18, (const uint8 *)request, sizeof(request) - 1);
			c->snd_nxt += sizeof(request) - 1;
			c->t_sent = clock_ticks;
		}
		return;
	}
	if (fl & 0x10) {
		if ((int32)(ack - c->snd_una) > 0 && (int32)(ack - c->snd_nxt) <= 0)
			c->snd_una = ack;
	}
	bool reply = false;
	if (dl > 0) {
		if (seq == c->rcv_nxt) {
			for (int i = 0; i < dl; i++) {
				size_t off = c->got + i;
				if (c->k < 0) {		// find the server: the pattern of its first bytes
					for (int k = 0; k < next_k; k++)
						if (pattern(k, 0) == d[0] && pattern(k, 1) == d[1] && pattern(k, 2) == d[2]) {
							bool used = false;
							for (size_t j = 0; j < mc.size(); j++)
								if (mc[j].k == k) used = true;
							if (!used) { c->k = k; break; }
						}
					CHECK(c->k >= 0);
				}
				if (d[i] != pattern(c->k, off))
					c->bad_data++;
			}
			c->got += dl;
			c->rcv_nxt += dl;
		}
		reply = true;
	}
	if ((fl & 0x01) && seq + dl == c->rcv_nxt && !c->fin_rcvd) {
		c->fin_rcvd = true;
		c->rcv_nxt++;
	}
	if (fl & 0x01)
		reply = true;					// also a retransmitted FIN: our ACK was lost
	if (reply) {
		if (small_windows)
			c->wnd = (rnd() % 4) == 0 ? 0 : 200 + rnd() % 3000;
		mac_tcp(*c, c->snd_nxt, c->rcv_nxt, 0x10);
	}
	if (c->fin_rcvd && !c->fin_sent && c->snd_una == c->snd_nxt) {
		c->fin_sent = true;
		mac_tcp(*c, c->snd_nxt, c->rcv_nxt, 0x11);
		c->snd_nxt++;
		c->t_sent = clock_ticks;
	}
	if (c->fin_sent && c->snd_una == c->snd_nxt)
		c->state = M_DONE;
}

// The protocol handler the Mac attached: reads the frame like OT would
extern "C" void Execute68k(uint32 addr, M68kRegisters *r)
{
	CHECK(addr == handler_addr[0] || addr == handler_addr[1]);
	handler_calls[addr == handler_addr[1]]++;
	CHECK(r->a[4] == ether_data + ed_ReadPacket);
	CHECK(r->a[3] == ether_data + ed_RHA + 14);
	// Inside Macintosh allows a handler to ReadPacket 8 bytes into the RHA (a3)
	if (r->a[3] + 8 > ether_data + ed_ReadPacket)
		rha_overruns++;
	CHECK(r->d[1] <= FRAME_MAX - 14);
	uint8 f[1600];
	Mac2Host_memcpy(f, ether_data + ed_RHA, 14);
	memcpy(f + 14, Mac2HostAddr(r->a[0]), r->d[1]);
	frames_to_mac++;
	if (addr != handler_addr[0] && addr != handler_addr[1])
		return;
	if (drop_to_mac_pct && (int)(rnd() % 100) < drop_to_mac_pct)
		return;
	if (get16(f + 12) == 0x0800 && f[14 + 9] == 6)
		mac_segment(f + 14, r->d[1]);
}

// Mac retransmissions
static void mac_timers(void)
{
	for (size_t i = 0; i < mc.size(); i++) {
		MacConn &c = mc[i];
		if (clock_ticks - c.t_sent < 60)
			continue;
		c.t_sent = clock_ticks;
		if (c.state == M_SYNSENT)
			mac_tcp(c, c.iss, 0, 0x02);
		else if (c.state == M_ESTAB) {
			if (c.snd_una != c.snd_nxt && !c.fin_sent)
				mac_tcp(c, c.iss + 1, c.rcv_nxt, 0x18, (const uint8 *)request, sizeof(request) - 1);
			else if (c.fin_sent && c.snd_una != c.snd_nxt)
				mac_tcp(c, c.snd_nxt - 1, c.rcv_nxt, 0x11);
			else
				mac_tcp(c, c.snd_nxt, c.rcv_nxt, 0x10, NULL, 0, small_windows ? 2000 : 0xffff);	// window update
		}
	}
}

// ---------------------------------------------------------------------
//  Driving the NAT
// ---------------------------------------------------------------------

static void nat_setup(void)
{
	nat_exit();
	memset(ss, 0, sizeof(ss));
	open_socks = double_closes = 0;
	mc.clear();
	next_k = 0;
	rx_ring = (Frame *)AllocVec(sizeof(Frame) * RX_FRAMES, MEMF_PUBLIC | MEMF_CLEAR);
	tx_ring = (Frame *)AllocVec(sizeof(Frame) * TX_FRAMES, MEMF_PUBLIC | MEMF_CLEAR);
	rx_head = rx_tail = tx_head = tx_tail = 0;
	num_handlers = 0;
	reset_req = reset_done = 0;
	memset(err_count, 0, sizeof(err_count));
	memset(tcp, 0, sizeof(tcp));
	memset(dns_cache, 0, sizeof(dns_cache));
	memcpy(ether_addr, mac_mac, 6);
	for (int i = 0; i < MAX_UDP; i++)
		udp[i].sock = -1;
	for (int i = 0; i < MAX_TCP; i++) {
		tcp[i].state = T_FREE;
		tcp[i].sock = -1;
	}
	ether_data = 0x100;
	memset(mac_mem + ether_data, 0, SIZEOF_etherdata);
	CHECK(nat_attach_ph(0x0800, handler_addr[0]) == noErr);
	log_errors = log_warnings = 0;
	drop_to_nat_pct = drop_to_mac_pct = 0;
	small_windows = false;
}

static void nat_teardown(void)
{
	for (int i = 0; i < MAX_UDP; i++)
		if (udp[i].sock >= 0) {
			CloseSocket(udp[i].sock);
			udp[i].sock = -1;
		}
	for (int i = 0; i < MAX_TCP; i++) {
		tcp_release(&tcp[i]);
		tcp[i].state = T_FREE;
	}
	nat_exit();
	CHECK(open_socks == 0);
	CHECK(double_closes == 0);
	CHECK(allocs == 0);
}

// One worker round, with the Mac acting in between WaitSelect() and the work, as it can
static void nat_round(void (*between)(void) = NULL)
{
	fd_set rf, wf;
	bool active;
	nat_fdsets(&rf, &wf, &active);
	sim_select(&rf, &wf);
	if (between)
		between();
	nat_service(&rf, &wf);
	nat_interrupt();
}

static void run(int rounds)
{
	for (int i = 0; i < rounds; i++) {
		nat_round();
		clock_ticks++;
		mac_timers();
	}
}

static void transfer(int conns, size_t bytes, int loss, bool small)
{
	nat_setup();
	server_bytes = bytes;
	drop_to_nat_pct = drop_to_mac_pct = loss;
	small_windows = small;
	for (int i = 0; i < conns; i++)
		mac_open(49152 + i);
	for (int r = 0; r < 200000; r++) {
		run(1);
		int done = 0;
		for (size_t i = 0; i < mc.size(); i++)
			if (mc[i].state == M_DONE)
				done++;
		if (done == conns)
			break;
	}
	for (size_t i = 0; i < mc.size(); i++) {
		if (mc[i].state != M_DONE || mc[i].got != bytes || mc[i].bad_data)
			printf("  conn %d: state %d got %zu of %zu, bad %d\n", (int)i, mc[i].state, mc[i].got, bytes, mc[i].bad_data);
		CHECK(mc[i].state == M_DONE);
		CHECK(mc[i].got == bytes);
		CHECK(mc[i].bad_data == 0);
	}
	// what the servers got from the Mac
	for (int i = 0; i < 64; i++)
		if (ss[i].used && ss[i].stream)
			CHECK(ss[i].from_nat == request);
	run(TCP_TIMEWAIT + 10);
	CHECK(open_socks == 0);
	CHECK(log_errors == 0);
	nat_teardown();
	printf("ok   transfer %d x %zu bytes, loss %d%%%s\n", conns, bytes, loss, small ? ", small windows" : "");
}

static void test_wds(void)
{
	nat_setup();
	uint8 f[1514];
	memset(f, 0, sizeof(f));
	memcpy(f, gw_mac, 6);
	put16(f + 12, 0x0800);
	// exactly 1514: taken
	CHECK(mac_send_frame(f, 1514, false) == noErr);
	CHECK(tx_ring[0].len == 1514);
	// two entries adding up to 1515, and a single garbage entry of 65535 bytes: refused, nothing written
	memset(tx_ring[1].data, 0x5a, sizeof(tx_ring[1].data));
	WriteMacInt16(WDS, 14); WriteMacInt32(WDS + 2, FRAMEBUF);
	WriteMacInt16(WDS + 6, 1501); WriteMacInt32(WDS + 8, FRAMEBUF + 14);
	WriteMacInt16(WDS + 12, 0);
	CHECK(nat_write(WDS) == eLenErr);
	WriteMacInt16(WDS, 0xffff); WriteMacInt32(WDS + 2, 0);
	WriteMacInt16(WDS + 6, 0);
	CHECK(nat_write(WDS) == eLenErr);
	CHECK(tx_ring[1].data[14] == 0x5a);
	CHECK(tx_head == 1);
	CHECK(log_errors == 2);
	// shorter than a header
	WriteMacInt16(WDS, 10); WriteMacInt32(WDS + 2, FRAMEBUF); WriteMacInt16(WDS + 6, 0);
	CHECK(nat_write(WDS) == eLenErr);
	// a long run of tiny entries is bounded too
	for (int i = 0; i < 2000; i++) {
		WriteMacInt16(WDS + i * 6, 1);
		WriteMacInt32(WDS + i * 6 + 2, FRAMEBUF);
	}
	WriteMacInt16(WDS + 2000 * 6, 0);
	CHECK(nat_write(WDS) == eLenErr);
	// the log does not flood
	for (int i = 0; i < 100; i++)
		nat_write(WDS);
	CHECK(log_errors <= 5);
	run(5);
	nat_teardown();
	printf("ok   WDS longer than a frame is refused\n");
}

static void test_rha(void)
{
	transfer(1, 3000, 0, false);
	CHECK(rha_overruns == 0);
	CHECK(ed_RHA + 14 + 8 <= ed_ReadPacket && ed_ReadPacket + 24 <= SIZEOF_etherdata);
	printf("ok   8 bytes read into the RHA stay clear of ReadPacket\n");
}

static void test_port_reuse(void)
{
	nat_setup();
	server_bytes = 200000;					// still sending when the Mac restarts
	mac_open(49200);
	run(30);
	CHECK(mc[0].state == M_ESTAB && mc[0].got > 0);
	int s_old = -1;
	for (int i = 0; i < MAX_TCP; i++)
		if (tcp[i].state == T_ESTAB)
			s_old = tcp[i].sock;
	CHECK(s_old >= 0);
	// The Mac's stack restarts and knows nothing: same port, new sequence numbers
	mc[0].state = M_RESET;
	MacConn &n = mac_open(49200);
	(void)n;
	server_bytes = 5000;
	for (int r = 0; r < 3000 && mc[1].state != M_DONE; r++)
		run(1);
	CHECK(mc[1].synack_seen);
	CHECK(mc[1].state == M_DONE && mc[1].got == 5000 && mc[1].bad_data == 0);
	int live = 0;
	for (int i = 0; i < MAX_TCP; i++)
		if (tcp[i].state == T_ESTAB || tcp[i].state == T_SYNACK)
			live++;
	CHECK(live == 0);
	run(TCP_TIMEWAIT + 10);
	CHECK(open_socks == 0);
	nat_teardown();
	printf("ok   SYN reusing a live connection's ports replaces it\n");
}

static void test_reattach(void)
{
	nat_setup();
	server_bytes = 200000;
	mac_open(49300);
	mac_open(49301);
	run(40);
	CHECK(open_socks == 2);
	int before = handler_calls[0];
	CHECK(before > 0);
	// The owner of the IP handler went away without detaching; the new one attaches
	CHECK(nat_attach_ph(0x0800, handler_addr[1]) == noErr);
	CHECK(log_warnings == 1);
	mc.clear();
	run(3);
	CHECK(open_socks == 0);					// connections of the old stack instance dropped
	server_bytes = 3000;
	mac_open(49302);
	for (int r = 0; r < 2000 && mc[0].state != M_DONE; r++)
		run(1);
	CHECK(mc[0].state == M_DONE && mc[0].got == 3000);
	CHECK(handler_calls[0] == before);		// the old handler is never called again
	CHECK(handler_calls[1] > 0);
	// detach, attach: also a reset
	run(TCP_TIMEWAIT + 10);
	CHECK(nat_detach_ph(0x0800) == noErr);
	CHECK(nat_detach_ph(0x0800) == lapProtErr);
	CHECK(nat_attach_ph(0x0800, handler_addr[0]) == noErr);
	CHECK(nat_attach_ph(0x0806, handler_addr[0]) == noErr);
	run(3);
	nat_teardown();
	printf("ok   IP handler attached twice: replaced, old connections dropped\n");
}

static void test_table_full(void)
{
	nat_setup();
	server_bytes = 100000;
	small_windows = true;
	for (int i = 0; i < MAX_TCP; i++) {
		mac_open(50000 + i);
		run(3);
	}
	run(20);
	CHECK(open_socks == MAX_TCP);
	mac_open(50100);
	run(20);
	CHECK(mc.back().synack_seen);
	CHECK(open_socks == MAX_TCP);
	CHECK(log_warnings == 1);
	int reset = 0;
	for (size_t i = 0; i < mc.size(); i++)
		if (mc[i].state == M_RESET)
			reset++;
	CHECK(reset == 1);
	nat_teardown();
	printf("ok   full connection table: the longest idle one is dropped\n");
}

// A connection dies and its socket number is reused by a new connection between
// WaitSelect() and the work: the stale "readable" bit must not count for the new one
static int reuse_conn = -1;
static void reuse_between(void)
{
	MacConn &c = mc[0];
	mac_tcp(c, c.snd_nxt, c.rcv_nxt, 0x04);		// RST: old connection closes its socket
	c.state = M_RESET;
	mac_open(49401);
	reuse_conn = 1;
}

static void test_fd_reuse(void)
{
	nat_setup();
	server_bytes = 200000;
	mac_open(49400);
	run(20);
	CHECK(mc[0].state == M_ESTAB);
	int s_old = -1;
	for (int i = 0; i < MAX_TCP; i++)
		if (tcp[i].state == T_ESTAB)
			s_old = tcp[i].sock;
	nat_round(reuse_between);
	int s_new = -1;
	for (int i = 0; i < MAX_TCP; i++)
		if (tcp[i].state != T_FREE && tcp[i].state != T_TIMEWAIT)
			s_new = tcp[i].sock;
	CHECK(s_new == s_old);					// the same number, as bsdsocket would hand out
	CHECK(!mc[1].synack_seen);				// not "connected" on the old socket's bit
	CHECK(!ss[s_new].connected);
	for (int r = 0; r < 20000 && mc[1].state != M_DONE; r++)
		run(1);
	CHECK(mc[1].state == M_DONE && mc[1].got == 200000);
	nat_teardown();
	printf("ok   socket number reused within one round\n");
}

// Random frames from the Mac and random socket behaviour: nothing may go out of bounds
static void test_fuzz(void)
{
	nat_setup();
	server_bytes = 5000;
	uint8 f[1514];
	for (int i = 0; i < 40000; i++) {
		int len = 14 + rnd() % 1501;
		for (int j = 0; j < len; j++)
			f[j] = rnd();
		memcpy(f, gw_mac, 6);
		int kind = rnd() % 8;
		put16(f + 12, kind == 0 ? 0x0806 : kind == 1 ? 0x8035 : 0x0800);
		if (kind >= 2 && len >= 34) {
			uint8 *ip = f + 14;
			ip[0] = (rnd() % 8) ? 0x45 : 0x40 | (rnd() % 16);
			put16(ip + 2, (rnd() % 4) ? len - 14 : rnd());
			if (rnd() % 4) put16(ip + 6, 0);
			ip[9] = (rnd() % 3) == 0 ? 17 : (rnd() % 2) ? 6 : 1;
			put32(ip + 16, (rnd() % 3) == 0 ? DNS_IP : (rnd() % 2) ? GW_IP : 0x5DB8D800UL + rnd() % 4);
			uint8 *l4 = f + 34;
			put16(l4, 49152 + rnd() % 8);
			put16(l4 + 2, (rnd() % 2) ? 443 : (rnd() % 2) ? 53 : 67);
			if (ip[9] == 17) put16(l4 + 4, (rnd() % 4) ? len - 34 : rnd());
			if (ip[9] == 6) { l4[12] = (rnd() % 16) << 4; l4[13] = rnd(); }
			if (ip[9] == 1) l4[0] = 8;
		}
		mac_send_frame(f, len, false);
		if (rnd() % 4 == 0)
			for (int s = 0; s < 64; s++)
				if (ss[s].used && ss[s].stream && rnd() % 8 == 0) {
					ss[s].fail_connect = rnd() % 4 == 0;
					ss[s].recv_chunk = 1 + rnd() % 3000;
					ss[s].send_room = rnd() % 3 ? -1 : rnd() % 100;
				}
		nat_round();
		if (rnd() % 3 == 0)
			clock_ticks += rnd() % 200;
	}
	clock_ticks += TCP_IDLE_TIMEOUT + TCP_CONNECT_TIMEOUT + 100;
	run(20);
	CHECK(double_closes == 0);
	nat_teardown();
	printf("ok   fuzzed frames (40000)\n");
}

int main(void)
{
	MainTask = &sim_task;
	transfer(1, 100000, 0, false);
	transfer(8, 60000, 0, false);
	transfer(8, 40000, 10, false);
	transfer(6, 40000, 5, true);
	transfer(16, 20000, 3, true);
	test_wds();
	test_rha();
	test_port_reuse();
	test_reattach();
	test_table_full();
	test_fd_reuse();
	test_fuzz();
	printf("nat_test: all passed\n");
	return 0;
}
