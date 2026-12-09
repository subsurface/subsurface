// SPDX-License-Identifier: GPL-2.0
#ifndef LIBDIVECOMPUTER_H
#define LIBDIVECOMPUTER_H

#include <stdint.h>
#include <stdio.h>
#include <string>
#include <vector>

#include "equipment.h"
#include "divemode.h"

/* libdivecomputer */

#ifdef DC_VERSION /* prevent a warning with wingdi.h */
#undef DC_VERSION
#endif
#include <libdivecomputer/version.h>
#include <libdivecomputer/device.h>
#include <libdivecomputer/parser.h>

// Even if we have an old libdivecomputer, Uemis uses this
#ifndef DC_TRANSPORT_USBSTORAGE
#define DC_TRANSPORT_USBSTORAGE (1 << 6)
#define dc_usb_storage_open(stream, context, devname) (DC_STATUS_UNSUPPORTED)
#endif

struct dive;
struct divelog;
struct devices;

struct device_data_t {
	dc_descriptor_t *descriptor = nullptr;
	std::string vendor, product, devname;
	std::string model, btname;
	unsigned char *fingerprint = nullptr;
	unsigned int fsize = 0, fdeviceid = 0, fdiveid = 0;
	struct dc_event_devinfo_t devinfo = { };
	uint32_t diveid = 0;
	dc_device_t *device = nullptr;
	dc_context_t *context = nullptr;
	dc_iostream_t *iostream = nullptr;
	bool force_download = false;
	bool libdc_log = false;
	bool libdc_dump = false;
	bool bluetooth_mode = false;
	bool sync_time = false;
	FILE *libdc_logfile = nullptr;
	struct divelog *log = nullptr;
	void *androidUsbDeviceDescriptor = nullptr;
	device_data_t();
	~device_data_t();
	device_data_t(const device_data_t &) = default;
	device_data_t(device_data_t &&) = default;
	device_data_t &operator=(const device_data_t &) = default;
	device_data_t &operator=(device_data_t &&) = default;
};

const char *errmsg (dc_status_t rc);
std::string do_libdivecomputer_import(device_data_t *data);
int prepare_device_descriptor(int data_model, dc_family_t dc_fam, device_data_t &dev_data);
dc_status_t libdc_buffer_parser(struct dive *dive, device_data_t *data, const unsigned char *buffer, int size);
enum cylinderuse cylinder_use_from_tank_usage(enum cylinderuse current_use, dc_tank_usage_t tank_usage,
					      enum divemode_t divemode, unsigned int ngases, unsigned int ntanks);

// AI-generated (Claude)
// The gas mix and tank (pressure sensor) of a cylinder, -1 for none.
struct cylinder_source {
	int gasmix;
	int tank;
};
bool tanks_linked_to_gasmixes(const std::vector<int> &tank_gasmix, unsigned int ngases);
std::vector<cylinder_source> match_tanks_to_gasmixes(const std::vector<int> &tank_gasmix, unsigned int ngases);
std::vector<int> gasmix_cylinders(const std::vector<cylinder_source> &cylinders, unsigned int ngases,
				  const std::vector<bool> &used = {});
bool apply_tank_gas_guesses(std::vector<int> &tank_gasmix, const std::vector<int> &guess,
			    const std::vector<dc_tank_usage_t> &tank_usage, unsigned int ngases);

void libdc_fixup_cylinder_pressures(struct dive *dive, bool clear_backend_pressures);
// AI-generated (Claude)
// The callback of dc_parser_samples_foreach() that adds the samples to the
// divecomputer passed as userdata. Declared here for the tests.
void sample_cb(dc_sample_type_t type, const dc_sample_value_t *pvalue, void *userdata);
void logfunc(dc_context_t *context, dc_loglevel_t loglevel, const char *file, unsigned int line, const char *function, const char *msg, void *userdata);
dc_descriptor_t *get_descriptor(dc_family_t type, unsigned int model);

extern int import_thread_cancelled;
extern std::string progress_bar_text;
extern void (*progress_callback)(const std::string &text);
extern double progress_bar_fraction;

dc_status_t ble_packet_open(dc_iostream_t **iostream, dc_context_t *context, const char* devaddr, void *userdata);
dc_status_t rfcomm_stream_open(dc_iostream_t **iostream, dc_context_t *context, const char* devaddr);
dc_status_t ftdi_open(dc_iostream_t **iostream, dc_context_t *context);
dc_status_t serial_usb_android_open(dc_iostream_t **iostream, dc_context_t *context, void *androidUsbDevice);

dc_loglevel_t get_libdivecomputer_loglevel();
dc_status_t divecomputer_device_open(device_data_t *data);
dc_status_t divecomputer_sync_time(const device_data_t &data);

unsigned int get_supported_transports(device_data_t *data);

extern std::string logfile_name;
extern std::string dumpfile_name;

#endif // LIBDIVECOMPUTER_H
