/* IOP driver for the DragonRise 0079:0011 USB HID dance mat.
 *
 * The mat is a HID 1.10 device with one interrupt-IN endpoint. Its raw input
 * report is 8 bytes; the driver publishes the latest report through the
 * iomanX character device d2rpad:state as:
 *
 *   { u8 connected; u8 raw[8]; }
 *
 * connected becomes 1 after the first interrupt report and returns to 0 on
 * disconnect. The report layout is decoded on the EE in src/core/hidpad.c.
 */

#include <errno.h>
#include <loadcore.h>
#include <usbd_macro.h>

#include "irx_imports.h"

#define MODNAME "d2r_hidpad"
IRX_ID(MODNAME, 1, 0);

#define HIDPAD_VENDOR_ID 0x0079
#define HIDPAD_PRODUCT_ID 0x0011
#define HIDPAD_REPORT_SIZE 8
#define HIDPAD_STATE_SIZE 9

#define HIDPAD_DEVICE_NAME "d2rpad"
#define HIDPAD_STATE_FILE "state"

struct hidpad_device {
    int dev_id;
    int config_pipe;
    int data_pipe;
    int packet_size;
    u8 interface_number;
    u8 config_value;
    volatile int active;
    u8 rx[HIDPAD_REPORT_SIZE];
} __attribute__((aligned(16)));

struct hidpad_published {
    u8 connected;
    u8 raw[HIDPAD_REPORT_SIZE];
};

static struct hidpad_device g_device;
static struct hidpad_published g_published;

static void publish_state(int connected, const u8 *raw, int count)
{
    int state;
    int i;

    CpuSuspendIntr(&state);
    g_published.connected = connected ? 1 : 0;
    for (i = 0; i < HIDPAD_REPORT_SIZE; i++) {
        if (connected && raw && i < count) {
            g_published.raw[i] = raw[i];
        } else {
            g_published.raw[i] = 0;
        }
    }
    CpuResumeIntr(state);
}

static void read_state(u8 out[HIDPAD_STATE_SIZE])
{
    int state;
    int i;

    CpuSuspendIntr(&state);
    out[0] = g_published.connected;
    for (i = 0; i < HIDPAD_REPORT_SIZE; i++) {
        out[1 + i] = g_published.raw[i];
    }
    CpuResumeIntr(state);
}

static void config_done(int result, int bytes, void *arg);
static void report_done(int result, int count, void *arg);

/* Kept separate from probe so the descriptor walk only runs on a match. */
static int find_hid_endpoint(int dev_id, UsbConfigDescriptor **out_conf,
                             UsbInterfaceDescriptor **out_intf,
                             UsbEndpointDescriptor **out_ep)
{
    UsbDeviceDescriptor *dev;
    UsbConfigDescriptor *conf;
    UsbInterfaceDescriptor *intf = 0;
    UsbEndpointDescriptor *ep = 0;
    u8 *p;
    u8 *end;

    dev = (UsbDeviceDescriptor *)sceUsbdScanStaticDescriptor(dev_id, 0, USB_DT_DEVICE);
    if (!dev) {
        return 0;
    }
    conf = (UsbConfigDescriptor *)sceUsbdScanStaticDescriptor(dev_id, dev, USB_DT_CONFIG);
    if (!conf) {
        return 0;
    }
    if (conf->wTotalLength < sizeof(UsbConfigDescriptor)) {
        return 0;
    }
    p = (u8 *)conf + conf->bLength;
    end = (u8 *)conf + conf->wTotalLength;
    while (p + 2 <= end) {
        u8 length = p[0];
        u8 type = p[1];

        if (length < 2 || p + length > end) {
            break;
        }
        if (type == USB_DT_INTERFACE && length >= sizeof(UsbInterfaceDescriptor)) {
            UsbInterfaceDescriptor *candidate = (UsbInterfaceDescriptor *)p;

            if (candidate->bInterfaceClass == USB_CLASS_HID &&
                candidate->bNumEndpoints > 0) {
                intf = candidate;
                ep = 0;
            } else {
                intf = 0;
                ep = 0;
            }
        } else if (type == USB_DT_ENDPOINT && intf &&
                   length >= sizeof(UsbEndpointDescriptor)) {
            UsbEndpointDescriptor *candidate = (UsbEndpointDescriptor *)p;

            if ((candidate->bmAttributes & USB_ENDPOINT_XFERTYPE_MASK) ==
                    USB_ENDPOINT_XFER_INT &&
                (candidate->bEndpointAddress & USB_ENDPOINT_DIR_MASK) == USB_DIR_IN) {
                ep = candidate;
                break;
            }
        }
        p += length;
    }
    if (!intf || !ep) {
        return 0;
    }
    *out_conf = conf;
    *out_intf = intf;
    *out_ep = ep;
    return 1;
}

static int mat_probe(int dev_id)
{
    UsbDeviceDescriptor *dev;

    if (g_device.active) {
        return 0;
    }
    dev = (UsbDeviceDescriptor *)sceUsbdScanStaticDescriptor(dev_id, 0, USB_DT_DEVICE);
    if (!dev) {
        return 0;
    }
    if (dev->idVendor != HIDPAD_VENDOR_ID || dev->idProduct != HIDPAD_PRODUCT_ID) {
        return 0;
    }
    return 1;
}

static void stop_device(struct hidpad_device *dev)
{
    dev->active = 0;
    publish_state(0, 0, 0);
}

static void report_done(int result, int count, void *arg)
{
    struct hidpad_device *dev = (struct hidpad_device *)arg;

    if (!dev || !dev->active) {
        return;
    }
    if (result != USB_RC_OK) {
        printf("D2RPAD: report error %d\n", result);
        stop_device(dev);
        return;
    }
    if (count > 0) {
        if (count > HIDPAD_REPORT_SIZE) {
            count = HIDPAD_REPORT_SIZE;
        }
        publish_state(1, dev->rx, count);
    }
    memset(dev->rx, 0, sizeof(dev->rx));
    if (sceUsbdInterruptTransfer(dev->data_pipe, dev->rx, dev->packet_size,
                                 report_done, dev) != USB_RC_OK) {
        printf("D2RPAD: cannot re-arm interrupt transfer\n");
        stop_device(dev);
    }
}

static void config_done(int result, int bytes, void *arg)
{
    struct hidpad_device *dev = (struct hidpad_device *)arg;

    (void)bytes;
    if (!dev || !dev->active) {
        return;
    }
    if (result != USB_RC_OK) {
        printf("D2RPAD: set configuration failed %d\n", result);
        stop_device(dev);
        return;
    }
    memset(dev->rx, 0, sizeof(dev->rx));
    if (sceUsbdInterruptTransfer(dev->data_pipe, dev->rx, dev->packet_size,
                                 report_done, dev) != USB_RC_OK) {
        printf("D2RPAD: cannot start interrupt transfer\n");
        stop_device(dev);
    }
}

static int mat_connect(int dev_id)
{
    UsbConfigDescriptor *conf;
    UsbInterfaceDescriptor *intf;
    UsbEndpointDescriptor *ep;
    int config_pipe;
    int data_pipe;
    int max_packet;

    if (g_device.active) {
        return 1;
    }
    if (!find_hid_endpoint(dev_id, &conf, &intf, &ep)) {
        printf("D2RPAD: no HID interrupt endpoint\n");
        return 1;
    }
    max_packet = ep->wMaxPacketSizeLB | ((int)ep->wMaxPacketSizeHB << 8);
    if (max_packet < 1) {
        return 1;
    }
    config_pipe = sceUsbdOpenPipe(dev_id, 0);
    if (config_pipe < 0) {
        printf("D2RPAD: cannot open control pipe\n");
        return 1;
    }
    data_pipe = sceUsbdOpenPipe(dev_id, ep);
    if (data_pipe < 0) {
        printf("D2RPAD: cannot open interrupt pipe\n");
        sceUsbdClosePipe(config_pipe);
        return 1;
    }

    memset(&g_device, 0, sizeof(g_device));
    g_device.dev_id = dev_id;
    g_device.config_pipe = config_pipe;
    g_device.data_pipe = data_pipe;
    g_device.packet_size = max_packet > HIDPAD_REPORT_SIZE ? HIDPAD_REPORT_SIZE
                                                            : max_packet;
    g_device.interface_number = intf->bInterfaceNumber;
    g_device.config_value = conf->bConfigurationValue;
    g_device.active = 1;

    if (sceUsbdSetConfiguration(config_pipe, conf->bConfigurationValue,
                                config_done, &g_device) != USB_RC_OK) {
        printf("D2RPAD: cannot set configuration\n");
        stop_device(&g_device);
        return 1;
    }
    printf("D2RPAD: connected\n");
    return 0;
}

static int mat_disconnect(int dev_id)
{
    if (g_device.active && g_device.dev_id == dev_id) {
        stop_device(&g_device);
        printf("D2RPAD: disconnected\n");
    }
    return 0;
}

static sceUsbdLddOps g_ldd = {
    .name = "D2RPad",
    .probe = mat_probe,
    .connect = mat_connect,
    .disconnect = mat_disconnect,
};

static int hidpad_open(iomanX_iop_file_t *file, const char *name, int flags, int mode)
{
    (void)file;
    (void)flags;
    (void)mode;
    /* newlib normalizes some device paths to "d2rpad:/state". */
    if (name[0] == '/') {
        name++;
    }
    if (strcmp(name, HIDPAD_STATE_FILE) != 0) {
        return -EIO;
    }
    return 0;
}

static int hidpad_close(iomanX_iop_file_t *file)
{
    (void)file;
    return 0;
}

static int hidpad_read(iomanX_iop_file_t *file, void *buffer, int size)
{
    u8 snapshot[HIDPAD_STATE_SIZE];

    (void)file;
    if (!buffer || size < HIDPAD_STATE_SIZE) {
        return -EIO;
    }
    read_state(snapshot);
    memcpy(buffer, snapshot, sizeof(snapshot));
    return HIDPAD_STATE_SIZE;
}

static int hidpad_init(iomanX_iop_device_t *device)
{
    (void)device;
    return 0;
}

static int hidpad_deinit(iomanX_iop_device_t *device)
{
    (void)device;
    return 0;
}

IOMANX_RETURN_VALUE_IMPL(EIO);

static iomanX_iop_device_ops_t g_ops = {
    .init = hidpad_init,
    .deinit = hidpad_deinit,
    .format = IOMANX_RETURN_VALUE(EIO),
    .open = hidpad_open,
    .close = hidpad_close,
    .read = hidpad_read,
    .write = IOMANX_RETURN_VALUE(EIO),
    .lseek = IOMANX_RETURN_VALUE(EIO),
    .ioctl = IOMANX_RETURN_VALUE(EIO),
    .remove = IOMANX_RETURN_VALUE(EIO),
    .mkdir = IOMANX_RETURN_VALUE(EIO),
    .rmdir = IOMANX_RETURN_VALUE(EIO),
    .dopen = IOMANX_RETURN_VALUE(EIO),
    .dclose = IOMANX_RETURN_VALUE(EIO),
    .dread = IOMANX_RETURN_VALUE(EIO),
    .getstat = IOMANX_RETURN_VALUE(EIO),
    .chstat = IOMANX_RETURN_VALUE(EIO),
};

static iomanX_iop_device_t g_device_desc = {
    .name = HIDPAD_DEVICE_NAME,
    .type = IOP_DT_CHAR,
    .version = 1,
    .desc = "D2R USB HID dance mat",
    .ops = &g_ops,
};

int _start(int argc, char **argv)
{
    int result;

    (void)argc;
    (void)argv;
    memset(&g_device, 0, sizeof(g_device));
    memset(&g_published, 0, sizeof(g_published));

    result = AddDrv(&g_device_desc);
    if (result < 0) {
        printf("D2RPAD: AddDrv failed %d\n", result);
        return MODULE_NO_RESIDENT_END;
    }
    result = sceUsbdRegisterLdd(&g_ldd);
    if (result != USB_RC_OK) {
        printf("D2RPAD: usbd register failed %d\n", result);
        DelDrv(HIDPAD_DEVICE_NAME);
        return MODULE_NO_RESIDENT_END;
    }
    printf("D2RPAD: ready\n");
    return MODULE_RESIDENT_END;
}
