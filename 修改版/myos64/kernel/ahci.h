/* ahci.h : SATA AHCI controller + ATAPI/ATA over DMA (Alpha 1.82, D2) */
#ifndef MYOS_AHCI_H
#define MYOS_AHCI_H
#include "types.h"

/* Probe PCI for an AHCI controller, bring every implemented port up and
   register each device it finds in the block registry (blk.h).
   Returns the number of registered devices, or -1 when there is no AHCI. */
int ahci_init(void);

/* Diagnostics for the boot log / file manager. */
int ahci_ports(void);          /* ports with a device attached */
const char *ahci_last_error(void);

#endif
