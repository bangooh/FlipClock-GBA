#ifndef FLIPCLOCK_FLASH1M_H
#define FLIPCLOCK_FLASH1M_H
#include <stdint.h>
#define FC_IMAGE_BYTES 512
extern uint8_t fc_image[FC_IMAGE_BYTES];
extern int fc_status;
enum { FC_OK, FC_NO_CHIP, FC_FOREIGN, FC_WRITE_ERROR };
void fc_open(void);
void fc_sync(void);
#endif
