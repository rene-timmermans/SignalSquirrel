# Security

## Reporting a vulnerability

Please do not open a public issue for a vulnerability. Use **Report a vulnerability** on the
[Security page](https://github.com/rene-timmermans/SignalSquirrel/security) of this repository; only the
maintainer can read it. If that button is not there, open an issue that only asks for a private
way to get in touch, without details.

Say which version and system you use and how to reproduce the problem. Leave out real network names,
addresses and survey files, or replace them with made-up ones. You can expect a first answer within
two weeks.

## Supported versions

Fixes go into the next release. Only the latest release is supported; surveys and settings of
earlier versions keep working in it (see [docs/compatibility.md](docs/compatibility.md)).

## What SignalSquirrel trusts

- Everything received over the air or the network is untrusted: network names, beacon contents,
  answers of devices, and answers of the speed test server.
- A survey file (.ssq) may come from someone else. It is checked and limited in size when opened.
- The program runs without administrator rights and only contacts the network for a device scan, a
  speed test and scans; see the manual for what each one sends.

## Checking a download

`docs/releasing.md` describes how to verify that a file was built from this repository.
