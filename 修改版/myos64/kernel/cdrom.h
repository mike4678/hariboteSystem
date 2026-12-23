/* cdrom.h : optical drive (ATAPI PACKET, PIO) + ISO9660/Joliet (D1) */
#ifndef MYOS_CDROM_H
#define MYOS_CDROM_H
#include "types.h"

#define ISO_SEC 2048

struct iso_ent {
    char name[64];
    u32  lba;
    u32  size;
    u8   dir;
};

/* --- ATAPI layer (channel polling, no IRQ14/15 dependency) --- */
int  cd_init(void);            /* 0 = a packet device was found */
int  cd_ready(void);
int  cd_media(void);           /* a readable disc is in the drive */
u32  cd_blocks(void);          /* capacity in 2048B sectors */
u32  cd_gen(void);             /* media generation: bumped on insert/swap/eject */
int  cd_media_check(void);     /* TEST UNIT READY + READ CAPACITY */
int  cd_read(u32 lba, void *buf);   /* exactly one 2048B sector */
int  cd_eject(void);
int  cd_load(void);
int  cd_sense_asc(void);
void cd_model(char *out, int max);

/* --- ISO9660 (+Joliet) read-only mount --- */
int  iso_mount(void);
int  iso_sync(void);           /* re-mounts when the disc changed */
int  iso_ready(void);
int  iso_joliet(void);
u32  iso_total_blocks(void);
int  iso_have_drive(void);     /* an optical device exists (media or not) */
const char *iso_dev_name(void);
u32  iso_dev_gen(void);
u32  iso_dev_blocks(void);
void iso_volume_id(char *out, int max);
int  iso_list(const char *path, struct iso_ent *out, int max);  /* count, <0 error */
int  iso_read(const char *path, u8 *buf, int maxlen, int *psize);
void iso_boot_dump(void);

#endif
