# The download engine

`src/lib/nbdl.cpp` is the engine of the `wget` and `aria2c` applets.
The two applets differ only in their options, their defaults and their
output.

## Network

WinInet does the HTTP, HTTPS and FTP work. WinInet comes with Internet
Explorer 3 and later, so the applets operate on Windows 95. They use the
proxy settings of Internet Explorer.

HTTPS uses the TLS versions of the Windows version. Many servers today
need TLS 1.2 or later. Windows 7 and later have TLS 1.2. Older versions
cannot open these servers; the applets then show error 12157 or 12175.

## Several connections for one file

The engine first sends a normal request. If the server gives the size
and accepts byte ranges, and the file has at least two segments of
256 KiB, the engine:

1. Gives the output file its full size.
2. Divides the file into `-x` segments.
3. Uses the first request for the first segment, and opens a range
   request for each other segment, each in its own thread.
4. Writes each block at its offset. A critical section keeps each seek
   and write together.

A segment that fails tries again from its last byte. If a segment still
fails, the engine gets the full file again through one connection.

## Several files

`aria2c -j N` starts N threads. Each thread takes the next URL of the
list. A critical section gives out the list positions, because
`InterlockedIncrement` gives no value on Windows 95.

## Resume

With `-c`, the engine asks for the bytes after the end of the partial
file. An answer of 206 continues the file. An answer of 200 starts the
file again. An answer of 416 means that the file is complete.

## Checksums

`--checksum=md5=...`, `sha-1=...` or `sha-256=...` reads the file after
the download and compares its digest. The digests come from
`src/lib/nbhash.cpp`.
