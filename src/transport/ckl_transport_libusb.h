/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef CKL_TRANSPORT_LIBUSB_H
#define CKL_TRANSPORT_LIBUSB_H

#include <stddef.h>
#include "../carlink/ckl_session.h"

struct ckl_usb;

struct ckl_usb *ckl_usb_open(char *err, size_t errlen);
void ckl_usb_transport(struct ckl_usb *u, ckl_transport *t);
void ckl_usb_close(struct ckl_usb *u);

#endif
