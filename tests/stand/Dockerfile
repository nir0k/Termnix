# An OpenSSH and a Telnet server with one user for the test stand. The host keys are made when the
# image is built, so they stay the same between `docker compose down` and `up`; building the image
# again with `--no-cache` gives new keys, for checking a changed host key.
FROM alpine:3.24.3

RUN apk add --no-cache openssh-server busybox-extras bash htop vim tmux mc ncurses-terminfo \
    && ssh-keygen -A \
    && ssh-keygen -q -t ed25519 -N '' -C 'termnix test user CA' -f /etc/ssh/user_ca \
    && adduser -D -s /bin/bash termnix \
    && echo 'termnix:termnix' | chpasswd \
    && printf 'Привет из стенда Termnix. Hello from the Termnix stand.\n' > /home/termnix/README.txt \
    && chown termnix:termnix /home/termnix/README.txt

COPY sshd_config /etc/ssh/sshd_config
COPY entrypoint.sh /usr/local/bin/entrypoint.sh

EXPOSE 22 23
ENTRYPOINT ["/bin/sh", "/usr/local/bin/entrypoint.sh"]
