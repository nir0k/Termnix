# Security policy

## Supported versions

Only the latest release receives security fixes. Please check that a problem is still present in it before reporting.

## Reporting a vulnerability

Report vulnerabilities privately through GitHub: open the repository's **Security** tab and choose **Report a vulnerability**. Please do not open a public issue, discussion or pull request for a vulnerability.

A useful report includes the Termnix version, how it was installed, the steps or files that reproduce the problem and what an attacker gains. A reproducing export file or server setup helps most; remove your own hosts, keys and passwords from it first.

Reports are answered as soon as possible. Once a fix is released, the advisory is published with credit to the reporter unless they prefer otherwise.

## Scope

Termnix keeps credentials and handles untrusted input in several places, and problems there are in scope:

- The library: the encryption of passwords, private keys and passphrases, the key in the system keyring, the app lock, and protected collections and hosts.
- Connections: data sent by SSH, SFTP and Telnet servers and serial devices, host key checks, sign-in, jump hosts and port forwarding.
- The terminal: escape sequences, pasted text, and what a program on the host can make Termnix do.
- Files: file names, listings and contents from a server, and where downloads are written.
- Imported files: `.termnix` exports and private keys, which may come from another person.

Out of scope are problems that need an attacker who already controls the person's account or desktop session, and vulnerabilities in the Flatpak runtime or the system libraries, which go to their own projects.
