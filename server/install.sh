#!/bin/bash
set -e

mkdir -p /opt/remotedesk
cp -f "$(dirname "$0")/server.py" /opt/remotedesk/server.py
chmod +x /opt/remotedesk/server.py

cp -f "$(dirname "$0")/remotedesk.service" /etc/systemd/system/remotedesk.service
systemctl daemon-reload
systemctl enable remotedesk.service
systemctl restart remotedesk.service

if command -v ufw >/dev/null 2>&1; then
    ufw allow 5543/tcp >/dev/null 2>&1 || true
    ufw allow 5544/udp >/dev/null 2>&1 || true
fi

systemctl status remotedesk.service --no-pager
