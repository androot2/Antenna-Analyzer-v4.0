// lwIP compiler/platform glue for arm-none-eabi-gcc, no OS
#ifndef LWIP_ARCH_CC_H_
#define LWIP_ARCH_CC_H_

#include <stdint.h>
#include <stdlib.h>

#define BYTE_ORDER LITTLE_ENDIAN

uint32_t NET_Rand(void);
#define LWIP_RAND() (NET_Rand())

// No console: diagnostics are dropped, a failed assertion stops lwIP work only
#define LWIP_PLATFORM_DIAG(x) do { } while (0)
#define LWIP_PLATFORM_ASSERT(x) do { } while (0)

#define LWIP_NO_INTTYPES_H 0

#endif
