#ifndef SH_TEXTURE_PACK_H
#define SH_TEXTURE_PACK_H

#include <stdbool.h>
#include <stdint.h>

void sh_pack_configure(unsigned scale, bool dump);
void sh_pack_shutdown(void);
bool sh_pack_dump(unsigned width, unsigned height, const uint32_t *pixels, const uint8_t digest[32]);
bool sh_pack_contains(unsigned scale, const uint8_t digest[32], unsigned width, unsigned height);
bool sh_pack_read(unsigned scale, const uint8_t digest[32], unsigned width, unsigned height, void *pixels);
void sh_pack_status(unsigned *dumped, unsigned *built, unsigned *errors, bool *busy);

#endif
