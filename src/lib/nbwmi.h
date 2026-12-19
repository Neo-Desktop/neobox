/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbwmi.h - A small WMI query function for the applets that read one
 * or two WMI classes. The "wmi" applet has its own, full version.
 */
#ifndef NBWMI_H
#define NBWMI_H

#include <windows.h>

/*
 * Receives one object of a query. values[i] is the text of the
 * property props[i] (an empty string if the object has no value).
 * Returns FALSE to stop the query.
 */
typedef BOOL (*nb_wmi_row_fn)(const char *const *values, void *ctx);

/*
 * Runs the WQL query in the namespace ns (for example "ROOT\\WMI") and
 * calls fn for each object, with the nprops properties props. The
 * function starts and stops COM itself, and loads ole32.dll and
 * oleaut32.dll at run time. Waits at most timeout_ms for each object.
 * Returns S_OK, or the error of WMI (E_NOTIMPL if this Windows has no
 * COM).
 */
HRESULT nb_wmi_query(const char *ns, const char *query, const char *const *props, int nprops,
                     DWORD timeout_ms, nb_wmi_row_fn fn, void *ctx);

#endif
