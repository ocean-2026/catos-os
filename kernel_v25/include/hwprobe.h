/* hwprobe.h - one-shot machine self-description (feat/hw-1206 item 3).
 * Guest side of the "real-hardware preflight": PCI inventory, ACPI table
 * presence, E820 map.  Output goes to COM1 and VGA so a host script can
 * capture it without scraping the framebuffer.
 */
#ifndef HWPROBE_H
#define HWPROBE_H
void hwprobe_dump(void);
#endif
