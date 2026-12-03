#!/bin/sh
# Installs the optional public keys for the termnix user, starts the Telnet server in the
# background and runs the SSH server in the foreground with its log on stderr.
set -eu

if [ -n "${TERMNIX_AUTHORIZED_KEYS:-}" ]; then
    mkdir -p /home/termnix/.ssh
    printf '%s\n' "$TERMNIX_AUTHORIZED_KEYS" > /home/termnix/.ssh/authorized_keys
    chown -R termnix:termnix /home/termnix/.ssh
    chmod 700 /home/termnix/.ssh
    chmod 600 /home/termnix/.ssh/authorized_keys
fi

/usr/sbin/telnetd -l /bin/login -p 23
exec /usr/sbin/sshd -D -e
