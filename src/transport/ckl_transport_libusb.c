/* SPDX-License-Identifier: GPL-3.0-or-later
 * Transporte USB para PC (Linux/macOS/Windows) con libusb-1.0.
 * Sirve para probar el adaptador con el iPhone antes de tocar el coche. */
#include "ckl_transport_libusb.h"

#include <libusb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct ckl_usb {
    libusb_context *ctx;
    libusb_device_handle *h;
    unsigned char ep_in, ep_out;
    int iface;
};

static int usb_write(void *c, const uint8_t *data, size_t len, int timeout_ms)
{
    struct ckl_usb *u = (struct ckl_usb *)c;
    size_t off = 0;
    while (off < len) {
        int done = 0;
        int rc = libusb_bulk_transfer(u->h, u->ep_out, (unsigned char *)data + off,
                                      (int)(len - off), &done, (unsigned)timeout_ms);
        if (rc != 0 && rc != LIBUSB_ERROR_TIMEOUT)
            return -1;
        if (done <= 0)
            return -1;
        off += (size_t)done;
    }
    return 0;
}

static int usb_read(void *c, uint8_t *data, size_t len, int timeout_ms)
{
    struct ckl_usb *u = (struct ckl_usb *)c;
    int done = 0;
    int rc = libusb_bulk_transfer(u->h, u->ep_in, data, (int)len, &done,
                                  (unsigned)timeout_ms);
    if (rc == LIBUSB_ERROR_TIMEOUT)
        return done;
    if (rc != 0)
        return -1;
    return done;
}

static int find_endpoints(struct ckl_usb *u)
{
    struct libusb_config_descriptor *cfg = NULL;
    libusb_device *dev = libusb_get_device(u->h);
    int i, found = 0;
    if (libusb_get_active_config_descriptor(dev, &cfg) != 0)
        return -1;
    if (cfg->bNumInterfaces < 1) {
        libusb_free_config_descriptor(cfg);
        return -1;
    }
    {
        const struct libusb_interface_descriptor *id = &cfg->interface[0].altsetting[0];
        u->iface = id->bInterfaceNumber;
        for (i = 0; i < id->bNumEndpoints; i++) {
            const struct libusb_endpoint_descriptor *ep = &id->endpoint[i];
            if ((ep->bmAttributes & 3) != LIBUSB_TRANSFER_TYPE_BULK)
                continue;
            if (ep->bEndpointAddress & LIBUSB_ENDPOINT_IN) {
                u->ep_in = ep->bEndpointAddress;
                found |= 1;
            } else {
                u->ep_out = ep->bEndpointAddress;
                found |= 2;
            }
        }
    }
    libusb_free_config_descriptor(cfg);
    return found == 3 ? 0 : -1;
}

struct ckl_usb *ckl_usb_open(char *err, size_t errlen)
{
    static const uint16_t pids[] = { CKL_USB_PID_A, CKL_USB_PID_B };
    struct ckl_usb *u = (struct ckl_usb *)calloc(1, sizeof *u);
    size_t i;
    if (!u)
        return NULL;
    if (libusb_init(&u->ctx) != 0) {
        snprintf(err, errlen, "libusb_init ha fallado");
        free(u);
        return NULL;
    }
    for (i = 0; i < sizeof pids / sizeof pids[0] && !u->h; i++)
        u->h = libusb_open_device_with_vid_pid(u->ctx, CKL_USB_VID, pids[i]);
    if (!u->h) {
        snprintf(err, errlen, "no encuentro el adaptador %04x:%04x/%04x (¿permisos udev?)",
                 CKL_USB_VID, CKL_USB_PID_A, CKL_USB_PID_B);
        libusb_exit(u->ctx);
        free(u);
        return NULL;
    }
    libusb_set_auto_detach_kernel_driver(u->h, 1);
    libusb_set_configuration(u->h, 1); /* puede fallar si ya está activa: no es grave */
    if (find_endpoints(u) != 0 || libusb_claim_interface(u->h, u->iface) != 0) {
        snprintf(err, errlen, "no puedo reclamar la interfaz bulk del adaptador");
        libusb_close(u->h);
        libusb_exit(u->ctx);
        free(u);
        return NULL;
    }
    return u;
}

void ckl_usb_transport(struct ckl_usb *u, ckl_transport *t)
{
    t->ctx = u;
    t->write = usb_write;
    t->read = usb_read;
}

void ckl_usb_close(struct ckl_usb *u)
{
    if (!u)
        return;
    libusb_release_interface(u->h, u->iface);
    libusb_close(u->h);
    libusb_exit(u->ctx);
    free(u);
}
