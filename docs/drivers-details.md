# The neobox kernel driver: details

Refer to [drivers.md](drivers.md) for the overview.

## 1. Use a test-signed build

Do these steps as an administrator.

1. Put `nbkrnl.sys`, `nbkrnl64.sys` and `nbkrnl-test.cer` next to
   `neobox.exe`.
2. Run `neobox kdriver -t nbkrnl-test.cer`. This adds the test
   certificate to the Trusted Root and Trusted Publishers stores of
   the computer.
3. On 64-bit Windows Vista and later:
   1. On Windows 8 and later, turn Secure Boot off in the firmware
      settings.
   2. Run `bcdedit /set testsigning on`.
   3. Restart the computer. Windows shows "Test Mode" on the desktop.
4. Run `neobox kdriver -l`. The applet shows "The neobox driver is
   loaded."

To stop test mode, run `neobox kdriver -u`, then
`bcdedit /set testsigning off`, and restart the computer.

If Windows refuses the signature, the applets show error 577 or 1275
and these steps.

## 2. Build and sign the driver

`cmake/drivers.cmake` builds the driver when the clang-retro toolchain
is available. The CMake option `NEOBOX_DRIVERS` (default `ON`) controls
it. The build uses these clang-retro configurations:

| File | Configuration | Minimum Windows |
| --- | --- | --- |
| `nbkrnl.sys` | `win2000-ddk.cfg` | 2000 (x86) |
| `nbkrnl64.sys` | `vista-x64-ddk.cfg` | Vista and Server 2003 SP1 x64 |

If you set `NEOBOX_SIGN_PFX` to a PFX file, the build signs the driver
with `osslsigncode`. `NEOBOX_SIGN_PASS` gives the password of the PFX
file.

The CI workflow gets the PFX file from the repository secrets
`NEOBOX_SIGN_PFX_BASE64` (the PFX file in Base64) and
`NEOBOX_SIGN_PASS`. If these secrets are not set, the workflow makes a
new self-signed code signing certificate for each run. The workflow
uploads the `.sys` files and `nbkrnl-test.cer` with the programs.

## 3. Release signature

64-bit Windows 10 and 11 with Secure Boot load only drivers that
Microsoft signs. To get this signature:

1. Get an EV code signing certificate, or use Azure Trusted Signing.
2. Register the project in the Windows Hardware Developer Center.
3. Sign a CAB file that contains the driver, and send it for
   attestation signing.
4. Microsoft returns the driver with a Microsoft signature.

An attestation-signed driver loads on Windows 10 and 11 only. Windows
Vista to 8.1 (64-bit) need a cross-signed driver. Microsoft stopped new
cross-signing certificates in 2021. On these versions, use test mode.

## 4. Design

### 4.1 Device and access

The driver makes the device `\Device\nbkrnl` with the name
`\\.\nbkrnl`. The service name is `nbkrnl`. The driver accepts an open
request only from a caller that has the privilege
`SeLoadDriverPrivilege`. By default, only administrators have this
privilege.

`drivers/nbkioctl.h` gives the control codes and the structures. The
applets and the driver use the same file. All control codes use
`METHOD_BUFFERED`.

| Control code | Function |
| --- | --- |
| `IOCTL_NBK_VERSION` | Gives the interface version, the pointer size and the event types |
| `IOCTL_NBK_READ_MSR` | Reads one model-specific register on one processor |
| `IOCTL_NBK_FAULT` | Makes a bug check or a hang |
| `IOCTL_NBK_LEAK` | Allocates pool that the driver does not release, or releases it |
| `IOCTL_NBK_MONITOR` | Starts or stops the event callbacks |
| `IOCTL_NBK_READ_EVENTS` | Copies the events from the ring buffer |

### 4.2 Safety limits

- The driver reads only the Intel thermal registers 0x198, 0x19C,
  0x1A2 and 0x1B1. It refuses other registers, and it refuses all
  registers on a processor that is not Intel or that has no digital
  thermal sensor. A structured exception handler catches a fault.
- A fault request must contain the value `NBK_CONFIRM`. The
  `notmyfault` applet also asks the user first.
- The driver releases all leaked pool and removes all callbacks when
  it unloads.
- When the handle that started the monitor closes, the driver stops
  the callbacks.

### 4.3 Events

The driver keeps the events in a ring buffer of 2048 entries under a
spin lock. If the buffer is full, the driver counts the lost events
and gives a `lost` event at the next read.

| Event type | Kernel function |
| --- | --- |
| Process | `PsSetCreateProcessNotifyRoutine` |
| Image | `PsSetLoadImageNotifyRoutine` (only if Windows can remove it) |
| Thread | `PsSetCreateThreadNotifyRoutine` (only if Windows can remove it) |
| Registry | `CmRegisterCallback` (XP and later) |

The driver finds the optional functions with
`MmGetSystemRoutineAddress`. Thus the same driver loads on Windows
2000.

### 4.4 Not included

- File events. These need a file system minifilter.
- Windows 9x. A VxD can give these functions. It is a possible later
  task.
- AMD processor temperatures and fan sensor chips.
