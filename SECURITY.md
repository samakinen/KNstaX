# Security policy

## Supported versions

Fixes go to `main` and into the next release. There are no maintenance
branches: only the latest release is supported. The project is before 1.0, so
taking a fix can mean taking API changes too; [CHANGELOG.md](CHANGELOG.md)
names them.

## Reporting a vulnerability

Please do not open a public issue. Report it privately through GitHub:
[**Security → Report a vulnerability**](https://github.com/samakinen/KNstaX/security/advisories/new).

Useful to include:

- the version or commit, the platform and the enabled features
  (`CONFIG_KNX_*`);
- how the attacker reaches the device: on the TP1 line, on the IP network, or
  through a file given to the tools;
- the octets or the steps that show it. An input for one of the
  [fuzz targets](fuzz/README.md) is ideal.

This is a project maintained in spare time, without a guaranteed response
time. You will be told whether the report is accepted, and credited in the
advisory and the changelog unless you prefer not to be. Please allow time for
a fix to reach the products built on the stack before publishing details.

## What counts

In scope, for example:

- memory errors, hangs or crashes caused by received frames, a stored image or
  an imported file;
- Data Secure or KNX IP Secure accepting what it must refuse: forged, replayed
  or plain telegrams where a key is required;
- keys or passwords leaving the device, by a service, a log or a product file;
- reuse of a sending sequence number.

Known properties of KNX rather than faults of this stack: without Data Secure,
everybody on the line can read, control and reprogram a device, and without
IP Secure the same holds for everybody on its IP network. Anybody with physical
access to the bus can block it.

The stack is not certified and has had no independent security review.

## For product makers

- The Factory Default Setup Key is a secret of each device. It must not be in
  the firmware image or in a public log; see
  [Data Secure in a product](README.md#data-secure-in-a-product).
- Read-out protection and signed updates are the product's job, not the
  stack's: whoever can read the flash can read the keys.
- Follow the releases (Watch → Custom → Releases, Security alerts).
