/*
 *  ether_nat.h - Built-in NAT network mode ("ether nat"), see ether_nat.cpp
 */

#ifndef ETHER_NAT_H
#define ETHER_NAT_H

extern bool nat_init(void);
extern void nat_exit(void);
extern void nat_reset(void);
extern int16 nat_add_multicast(uint32 pb);
extern int16 nat_del_multicast(uint32 pb);
extern int16 nat_attach_ph(uint16 type, uint32 handler);
extern int16 nat_detach_ph(uint16 type);
extern int16 nat_write(uint32 wds);
extern void nat_interrupt(void);

#endif
