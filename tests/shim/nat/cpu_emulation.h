/* Host shim for tests/nat_test.cpp. Mac addresses: below MAC_MEM_SIZE they are
   offsets into mac_mem (the Mac's RAM: WDS, driver data); host buffers handed to
   the Mac (a frame in the receive ring) get a handle with bit 31 set. */
#ifndef CPU_EMULATION_H
#define CPU_EMULATION_H

#define MAC_MEM_SIZE 0x40000
extern uint8 mac_mem[MAC_MEM_SIZE];

uint8 *Mac2HostAddr(uint32 addr);
uint32 Host2MacAddr(uint8 *p);
uint32 ReadMacInt16(uint32 a);
uint32 ReadMacInt32(uint32 a);
void WriteMacInt16(uint32 a, uint32 v);
void WriteMacInt32(uint32 a, uint32 v);
void *Mac2Host_memcpy(void *dst, uint32 src, size_t n);
void *Host2Mac_memcpy(uint32 dst, const void *src, size_t n);

struct M68kRegisters;
extern "C" void Execute68k(uint32 addr, M68kRegisters *r);
void TriggerInterrupt(void);

#endif
