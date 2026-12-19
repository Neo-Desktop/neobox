# The neobox kernel driver

Some applets need functions that only the kernel has. neobox has one
small kernel driver for these functions: `nbkrnl.sys` (32-bit) and
`nbkrnl64.sys` (64-bit). Put the driver file next to `neobox.exe`. An
applet that needs the driver loads it when it starts. You must be an
administrator.

These applets use the driver:

| Applet | Driver function |
| --- | --- |
| `notmyfault` | Bug checks, a processor hang and pool leaks |
| `kmon` | Process, image, thread and registry events |
| `sensors -k` | Intel core and package temperatures |
| `kdriver` | Status, load and unload of the driver |

The driver operates on Windows 2000 and later. Windows 9x and NT 4.0
cannot load it.

## Signature

The CI build signs the driver with a test certificate. Windows loads a
test-signed driver only in some conditions:

| Windows | Test-signed driver |
| --- | --- |
| 2000, XP, Server 2003 (32-bit and 64-bit) | Loads. Windows does not examine the signature. |
| Vista to 11, 32-bit | Loads. |
| Vista to 8.1, 64-bit | Loads only in test mode. |
| 10 and 11, 64-bit | Loads only in test mode. Secure Boot must be off. |

Refer to [drivers-details.md](drivers-details.md) for the procedures
and for the design of the driver.
