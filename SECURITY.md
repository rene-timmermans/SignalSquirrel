# Security

## Report a vulnerability

Please do not open a public issue. Use **Report a vulnerability** on the
[Security tab](https://github.com/rene-timmermans/SignalSquirrel/security/advisories/new).
Reports in Dutch or English are welcome. Describe the version, the operating system and the steps.
Leave out real network names, addresses and survey files, or replace them with made-up ones.
You can expect a first answer within two weeks.

Only the [latest release](https://github.com/rene-timmermans/SignalSquirrel/releases/latest) receives fixes.
Surveys and settings of earlier versions keep working in it, see [compatibility](docs/compatibility.md).

## Check a download

Releases after 1.1.0 carry a signed statement of the workflow and commit that built them:

```sh
gh attestation verify FILE --repo rene-timmermans/SignalSquirrel
```

`SHA256SUMS` in each release detects damaged downloads: `sha256sum --ignore-missing -c SHA256SUMS`.

## Good to know

- Everything received over the air or the network is untrusted input: network names, beacon contents,
  answers of devices, and answers of the speed test server.
- A survey file (.ssq) may come from someone else. It is checked and limited in size when opened.
- The program runs without administrator rights and only contacts the network for a device scan, a
  speed test and scans; see the manual for what each one sends.
