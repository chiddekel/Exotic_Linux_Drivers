/* SPDX-License-Identifier: MIT
 * Include libc before redirecting calls: fortified open() can otherwise
 * resolve to libc's open alias even with -Dopen=card_open. Host model only. */
#include <fcntl.h>
#include <sys/ioctl.h>
#include "card.h"
#undef open
#undef ioctl
#define open card_open
#define ioctl card_ioctl
