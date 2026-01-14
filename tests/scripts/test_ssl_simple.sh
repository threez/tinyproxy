#!/bin/sh
# Simple SSL termination test

set -e

echo "Starting test infrastructure..."
cd "$(dirname "$0")"

# Start webserver
perl webserver.pl --port 32123 --log-dir ../env/var/log/webserver --pid-file ../env/var/run/webserver/webserver.pid &
WEBSERVER_PID=$!
sleep 1

# Start tinyproxy with debug output in foreground
../../src/tinyproxy -d -D -c ../env/etc/tinyproxy/tinyproxy.conf 2>&1 | tee /tmp/tinyproxy-debug.log &
TINYPROXY_PID=$!
sleep 2

echo "Testing SSL connection..."
echo "Tinyproxy PID: $TINYPROXY_PID"
echo "Webserver PID: $WEBSERVER_PID"

# Try connecting with openssl s_client
printf "GET http://127.0.0.1:32123/ HTTP/1.0\r\n\r\n" | \
  timeout 5 openssl s_client -connect 127.0.0.1:12322 -quiet -no_ign_eof 2>&1 || echo "Connection test done"

echo "Cleaning up..."
kill $TINYPROXY_PID $WEBSERVER_PID 2>/dev/null || true
sleep 1

echo "Tinyproxy debug output:"
cat /tmp/tinyproxy-debug.log 2>/dev/null || echo "No debug log"
