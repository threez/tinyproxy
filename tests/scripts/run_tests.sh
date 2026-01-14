#!/bin/sh

# testsuite runner for tinyproxy
#
# Copyright (C) 2009 Michael Adam <obnox@samba.org>
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the Free
# Software Foundation; either version 2 of the License, or (at your option)
# any later version.
#
# This program is distributed in the hope that it will be useful, but WITHOUT
# ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
# FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
# more details.
#
# You should have received a copy of the GNU General Public License along with
# this program; if not, see <http://www.gnu.org/licenses/>.

# ANSI color codes
if test -t 1; then
	# Terminal supports colors
	COLOR_RESET='\033[0m'
	COLOR_BOLD='\033[1m'
	COLOR_DIM='\033[2m'
	COLOR_RED='\033[0;31m'
	COLOR_GREEN='\033[0;32m'
	COLOR_YELLOW='\033[0;33m'
	COLOR_BLUE='\033[0;34m'
	COLOR_CYAN='\033[0;36m'
	COLOR_GRAY='\033[0;90m'
	COLOR_BOLD_RED='\033[1;31m'
	COLOR_BOLD_GREEN='\033[1;32m'
	COLOR_BOLD_YELLOW='\033[1;33m'
	COLOR_BOLD_BLUE='\033[1;34m'
	COLOR_BOLD_CYAN='\033[1;36m'
else
	# No color support
	COLOR_RESET=''
	COLOR_BOLD=''
	COLOR_DIM=''
	COLOR_RED=''
	COLOR_GREEN=''
	COLOR_YELLOW=''
	COLOR_BLUE=''
	COLOR_CYAN=''
	COLOR_GRAY=''
	COLOR_BOLD_RED=''
	COLOR_BOLD_GREEN=''
	COLOR_BOLD_YELLOW=''
	COLOR_BOLD_BLUE=''
	COLOR_BOLD_CYAN=''
fi

# Test timeout (in seconds)
TEST_TIMEOUT=30

# Formatting helper functions
print_section_header() {
	printf "\n${COLOR_BOLD_BLUE}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${COLOR_RESET}\n"
	printf "${COLOR_BOLD_BLUE}  %s${COLOR_RESET}\n" "$1"
	printf "${COLOR_BOLD_BLUE}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${COLOR_RESET}\n"
}

print_subsection_header() {
	printf "\n${COLOR_BOLD_CYAN}━━━ %s${COLOR_RESET}\n" "$1"
}

print_subsection_skipped() {
	printf "${COLOR_BOLD_YELLOW}━━━ %s ${COLOR_RESET}${COLOR_YELLOW}SKIPPED${COLOR_RESET}\n" "$1"
}

print_test_name() {
	printf "  ${COLOR_CYAN}→${COLOR_RESET} %s..." "$1"
}

print_test_pass() {
	printf " ${COLOR_BOLD_GREEN}✓ PASS${COLOR_RESET}\n"
}

print_test_fail() {
	local exit_code="$1"
	local detail="$2"
	if test -n "$detail"; then
		printf " ${COLOR_BOLD_RED}✗ FAIL${COLOR_RESET} ${COLOR_GRAY}(%s)${COLOR_RESET}\n" "$detail"
	else
		printf " ${COLOR_BOLD_RED}✗ FAIL${COLOR_RESET} ${COLOR_GRAY}(exit: %s)${COLOR_RESET}\n" "$exit_code"
	fi
}

print_test_timeout() {
	printf " ${COLOR_BOLD_RED}TIMEOUT${COLOR_RESET}\n"
}

print_test_pass_with_detail() {
	printf " ${COLOR_BOLD_GREEN}✓ PASS${COLOR_RESET} ${COLOR_GRAY}(%s)${COLOR_RESET}\n" "$1"
}

print_error_detail() {
	if test -n "$TINYPROXY_TESTS_DEBUG" ; then
		printf "${COLOR_DIM}%s:${COLOR_RESET}\n" "$1"
		cat "$2"
		printf "${COLOR_GRAY}──────────────────────────────────────${COLOR_RESET}\n"
	fi
}

print_final_summary() {
	local failed="$1"
	printf "\n${COLOR_BOLD}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${COLOR_RESET}\n"
	if test "$failed" = "0"; then
		printf "${COLOR_BOLD_GREEN}  ✓ ALL TESTS PASSED${COLOR_RESET}\n"
	else
		printf "${COLOR_BOLD_RED}  ✗ FAILURES: %s${COLOR_RESET}\n" "$failed"
	fi
	printf "${COLOR_BOLD}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${COLOR_RESET}\n"
}

SCRIPTS_DIR=$(cd "$(dirname "$0")" && pwd)
BASEDIR=$(cd "$SCRIPTS_DIR/../.." && pwd)
TESTS_DIR=$(cd "$SCRIPTS_DIR/.." && pwd)
TESTENV_DIR=$TESTS_DIR/env
LOG_DIR=$TESTENV_DIR/var/log

TINYPROXY_IP=127.0.0.1
TINYPROXY_PORT=12321
TINYPROXY_USER=$(id -un)
TINYPROXY_PID_DIR=$TESTENV_DIR/var/run/tinyproxy
TINYPROXY_PID_FILE=$TINYPROXY_PID_DIR/tinyproxy.pid
TINYPROXY_LOG_DIR=$LOG_DIR/tinyproxy
TINYPROXY_LOG_FILE=$TINYPROXY_LOG_DIR/tinyproxy.log
TINYPROXY_DATA_DIR=$TESTENV_DIR/usr/share/tinyproxy
TINYPROXY_CONF_DIR=$TESTENV_DIR/etc/tinyproxy
TINYPROXY_CONF_FILE=$TINYPROXY_CONF_DIR/tinyproxy.conf
TINYPROXY_FILTER_FILE=$TINYPROXY_CONF_DIR/filter
TINYPROXY_STDERR_LOG=$TINYPROXY_LOG_DIR/tinyproxy.stderr.log
TINYPROXY_BIN=$BASEDIR/src/tinyproxy
TINYPROXY_STATHOST_IP="127.0.0.1"

WEBSERVER_IP=127.0.0.1
WEBSERVER_PORT=32123
WEBSERVER_PID_DIR=$TESTENV_DIR/var/run/webserver
WEBSERVER_PID_FILE=$WEBSERVER_PID_DIR/webserver.pid
WEBSERVER_LOG_DIR=$TESTENV_DIR/var/log/webserver
WEBSERVER_BIN_FILE=webserver.pl
WEBSERVER_BIN=$SCRIPTS_DIR/$WEBSERVER_BIN_FILE

WEBCLIENT_LOG=$LOG_DIR/webclient.log
WEBCLIENT_BIN=$SCRIPTS_DIR/webclient.pl

# SSL Configuration
TINYPROXY_SSL_PORT=12322
WEBSERVER_SSL_PORT=32124
SSL_DIR="$TESTENV_DIR/etc/tinyproxy/ssl"
TINYPROXY_SSL_CERT="$SSL_DIR/test-server.crt"
TINYPROXY_SSL_KEY="$SSL_DIR/test-server.key"
WEBSERVER_SSL_CERT="$SSL_DIR/test-webserver.crt"
WEBSERVER_SSL_KEY="$SSL_DIR/test-webserver.key"

provision_initial() {
	if test -e "$TESTENV_DIR" ; then
		TESTENV_DIR_OLD=$TESTENV_DIR.old
		if test -e "$TESTENV_DIR_OLD" ; then
			rm -rf "$TESTENV_DIR_OLD"
		fi
		mv "$TESTENV_DIR" "$TESTENV_DIR".old
	fi

	mkdir -p "$LOG_DIR"
}

provision_tinyproxy() {
	mkdir -p "$TINYPROXY_DATA_DIR"
	cp "$BASEDIR"/data/templates/default.html "$TINYPROXY_DATA_DIR"
	cp "$BASEDIR"/data/templates/debug.html "$TINYPROXY_DATA_DIR"
	cp "$BASEDIR"/data/templates/stats.html "$TINYPROXY_DATA_DIR"
	mkdir -p "$TINYPROXY_PID_DIR"
	mkdir -p "$TINYPROXY_LOG_DIR"
	mkdir -p "$TINYPROXY_CONF_DIR"

	cat >>"$TINYPROXY_CONF_FILE"<<EOF
User $TINYPROXY_USER
#Group $TINYPROXY_GROUP
Port $TINYPROXY_PORT
#Bind $TINYPROXY_IP
Listen $TINYPROXY_IP
Timeout 600
StatHost "$TINYPROXY_STATHOST_IP"
DefaultErrorFile "$TINYPROXY_DATA_DIR/debug.html"
ErrorFile 400 "$TINYPROXY_DATA_DIR/debug.html"
ErrorFile 403 "$TINYPROXY_DATA_DIR/debug.html"
ErrorFile 501 "$TINYPROXY_DATA_DIR/debug.html"
ErrorFile 502 "$TINYPROXY_DATA_DIR/debug.html"
StatFile "$TINYPROXY_DATA_DIR/stats.html"
Logfile "$TINYPROXY_LOG_FILE"
PidFile "$TINYPROXY_PID_FILE"
LogLevel Info
MaxClients 100
Allow 127.0.0.0/8
ViaProxyName "tinyproxy"
#DisableViaHeader Yes
ConnectPort 443
ConnectPort 563
#FilterURLs On
Filter "$TINYPROXY_FILTER_FILE"
XTinyproxy Yes
AddHeader "X-My-Header1" "Powered by Tinyproxy"
AddHeader "X-My-Header2" "Powered by Tinyproxy"
AddHeader "X-My-Header3" "Powered by Tinyproxy"
Upstream http 255.255.255.255:65535 ".invalid"
EOF

	# Add SSL configuration if certificates exist
	if test -f "$TINYPROXY_SSL_CERT" ; then
		cat >> "$TINYPROXY_CONF_FILE" <<EOF

# SSL/TLS Configuration (for testing)
sslport $TINYPROXY_SSL_PORT
sslcertificate "$TINYPROXY_SSL_CERT"
sslcertificatekey "$TINYPROXY_SSL_KEY"
sslciphersuite "HIGH:!aNULL:!MD5:!3DES:!RC4"
EOF
	fi

cat << 'EOF' > "$TINYPROXY_FILTER_FILE"
.*\.google-analytics\.com$
EOF
}

start_tinyproxy() {
	printf "starting tinyproxy..."
	$VALGRIND "$TINYPROXY_BIN" -c "$TINYPROXY_CONF_FILE" 2> "$TINYPROXY_STDERR_LOG"
	echo " done (listening on $TINYPROXY_IP:$TINYPROXY_PORT)"
}

reload_config() {
	printf "signaling tinyproxy to reload config..."
	pid=$(cat "$TINYPROXY_PID_FILE")
	#1: SIGHUP
	kill -1 "$pid" && echo "ok" || echo "fail"
}

stop_tinyproxy() {
	printf "killing tinyproxy..."
	pid=$(cat "$TINYPROXY_PID_FILE")
	kill "$pid"
	if test "$?" = "0" ; then
		echo " ok"
	else
		echo " error killing pid $pid"
		pgrep tinyproxy
		echo "### printing logfile"
		cat "$TINYPROXY_LOG_FILE"
		echo "### printing stderr logfile"
		cat "$TINYPROXY_STDERR_LOG"
	fi
}

provision_webserver() {
	mkdir -p "$WEBSERVER_PID_DIR"
	mkdir -p "$WEBSERVER_LOG_DIR"
}

generate_ssl_certificates() {
	mkdir -p "$SSL_DIR"

	printf "generating SSL certificates..."

	# Generate tinyproxy SSL certificate (for SSL termination)
	openssl req -x509 -newkey rsa:2048 -nodes \
		-keyout "$TINYPROXY_SSL_KEY" \
		-out "$TINYPROXY_SSL_CERT" \
		-days 365 \
		-subj "/CN=tinyproxy-test/O=Tinyproxy Test/C=US" \
		> /dev/null 2>&1

	if test "$?" != "0" ; then
		echo " FAILED (tinyproxy cert generation)"
		return 1
	fi

	# Generate webserver SSL certificate (for HTTPS backend)
	openssl req -x509 -newkey rsa:2048 -nodes \
		-keyout "$WEBSERVER_SSL_KEY" \
		-out "$WEBSERVER_SSL_CERT" \
		-days 365 \
		-subj "/CN=webserver-test/O=Tinyproxy Test/C=US" \
		> /dev/null 2>&1

	if test "$?" != "0" ; then
		echo " FAILED (webserver cert generation)"
		return 1
	fi

	# Set secure permissions on private keys
	chmod 600 "$TINYPROXY_SSL_KEY" "$WEBSERVER_SSL_KEY"

	echo " done"
	return 0
}

start_webserver() {
	printf "starting web server..."

	# Build command with SSL parameters if available
	if test -f "$WEBSERVER_SSL_CERT" ; then
		"$WEBSERVER_BIN" --port "$WEBSERVER_PORT" \
			--ssl-port "$WEBSERVER_SSL_PORT" \
			--ssl-cert "$WEBSERVER_SSL_CERT" \
			--ssl-key "$WEBSERVER_SSL_KEY" \
			--log-dir "$WEBSERVER_LOG_DIR" \
			--pid-file "$WEBSERVER_PID_FILE"
		echo " done"
		echo "  HTTP server listening on $WEBSERVER_IP:$WEBSERVER_PORT"
		echo "  HTTPS server listening on $WEBSERVER_IP:$WEBSERVER_SSL_PORT"
	else
		"$WEBSERVER_BIN" --port "$WEBSERVER_PORT" \
			--log-dir "$WEBSERVER_LOG_DIR" \
			--pid-file "$WEBSERVER_PID_FILE"
		echo " done. listening on $WEBSERVER_IP:$WEBSERVER_PORT"
	fi
}

stop_webserver() {
	printf  "killing webserver..."
	kill "$(cat "$WEBSERVER_PID_FILE")"
	if test "$?" = "0" ; then
		echo " ok"
	else
		echo " error"
    fi
}

wait_for_some_seconds() {
	seconds=$1
	if test "$seconds" = "" ; then
		seconds=1
	fi

	printf 'waiting for %s seconds.' "$seconds"

	for COUNT in $(seq 1 "$seconds") ; do
		sleep 1
		printf ' %s ' "$COUNT"
	done
	echo ' done'
}

run_basic_webclient_request() {
	# Run with timeout
	if command -v timeout > /dev/null 2>&1; then
		timeout "$TEST_TIMEOUT" "$WEBCLIENT_BIN" "$1" "$2" > "$WEBCLIENT_LOG" 2>&1
		WEBCLIENT_EXIT_CODE=$?
		if test "$WEBCLIENT_EXIT_CODE" = "124"; then
			print_test_timeout
			return 124
		fi
	else
		"$WEBCLIENT_BIN" "$1" "$2" > "$WEBCLIENT_LOG" 2>&1
		WEBCLIENT_EXIT_CODE=$?
	fi

	if test "$WEBCLIENT_EXIT_CODE" = "0" ; then
		print_test_pass
	else
		print_test_fail "$WEBCLIENT_EXIT_CODE"
		print_error_detail "webclient output" "$WEBCLIENT_LOG"
	fi

	return $WEBCLIENT_EXIT_CODE
}

run_curl_ssl_request() {
	# Use curl for SSL termination tests (HTTPS to proxy)
	# $1 = proxy URL (e.g., https://127.0.0.1:12322)
	# $2 = target URL (e.g., http://127.0.0.1:32123/)
	PROXY_URL="$1"
	TARGET_URL="$2"

	# Run with timeout
	if command -v timeout > /dev/null 2>&1; then
		timeout "$TEST_TIMEOUT" curl -s -f --max-time "$TEST_TIMEOUT" --proxy "$PROXY_URL" --proxy-insecure "$TARGET_URL" > "$WEBCLIENT_LOG" 2>&1
		CURL_EXIT_CODE=$?
		if test "$CURL_EXIT_CODE" = "124"; then
			print_test_timeout
			return 124
		fi
	else
		curl -s -f --max-time "$TEST_TIMEOUT" --proxy "$PROXY_URL" --proxy-insecure "$TARGET_URL" > "$WEBCLIENT_LOG" 2>&1
		CURL_EXIT_CODE=$?
	fi

	if test "$CURL_EXIT_CODE" = "0" ; then
		print_test_pass
	else
		print_test_fail "$CURL_EXIT_CODE"
		print_error_detail "curl output" "$WEBCLIENT_LOG"
	fi

	return $CURL_EXIT_CODE
}

run_failure_webclient_request() {
	ec=$1
	expected_error=$(($1 - 399))
	shift

	# Run with timeout
	if command -v timeout > /dev/null 2>&1; then
		timeout "$TEST_TIMEOUT" "$WEBCLIENT_BIN" "$1" "$2" "$3" "$4" > "$WEBCLIENT_LOG" 2>&1
		WEBCLIENT_EXIT_CODE=$?
		if test "$WEBCLIENT_EXIT_CODE" = "124"; then
			print_test_timeout
			return 1
		fi
	else
		"$WEBCLIENT_BIN" "$1" "$2" "$3" "$4" > "$WEBCLIENT_LOG" 2>&1
		WEBCLIENT_EXIT_CODE=$?
	fi

	if test "$WEBCLIENT_EXIT_CODE" = "$expected_error" ; then
		print_test_pass_with_detail "got expected HTTP $ec"
		return 0
	else
		print_test_fail "$WEBCLIENT_EXIT_CODE" "expected: $expected_error"
		print_error_detail "webclient output" "$WEBCLIENT_LOG"
	fi

	return 1
}

# "main"

provision_initial

# Generate SSL certificates if OpenSSL available (before provisioning so config can reference them)
if command -v openssl > /dev/null 2>&1; then
	generate_ssl_certificates
	if test "$?" != "0" ; then
		echo "WARNING: SSL certificate generation failed - SSL tests will be skipped"
	fi
else
	echo "INFO: OpenSSL not found - SSL tests will be skipped"
fi

provision_tinyproxy
provision_webserver

start_webserver
start_tinyproxy

wait_for_some_seconds 1

FAILED=0

basic_test() {
	print_test_name "Direct webserver connection"
	run_basic_webclient_request "$WEBSERVER_IP:$WEBSERVER_PORT" /
	test "$?" = "0" || FAILED=$((FAILED + 1))

	print_test_name "Connection through proxy"
	run_basic_webclient_request "$TINYPROXY_IP:$TINYPROXY_PORT" "http://$WEBSERVER_IP:$WEBSERVER_PORT/"
	test "$?" = "0" || FAILED=$((FAILED + 1))

	print_test_name "Statspage via stathost"
	run_basic_webclient_request "$TINYPROXY_IP:$TINYPROXY_PORT" "http://$TINYPROXY_STATHOST_IP"
	test "$?" = "0" || FAILED=$((FAILED + 1))
}

ext_test() {
	print_test_name "Bogus request (expect 400)"
	run_failure_webclient_request 400 --method="BIG FART" "$TINYPROXY_IP:$TINYPROXY_PORT" "http://$WEBSERVER_IP:$WEBSERVER_PORT"
	test "$?" = "0" || FAILED=$((FAILED + 1))

	print_test_name "Filtered domain (expect 403)"
	run_failure_webclient_request 403 "$TINYPROXY_IP:$TINYPROXY_PORT" "http://badgoy.google-analytics.com/"
	test "$?" = "0" || FAILED=$((FAILED + 1))

	print_test_name "Denied port CONNECT (expect 403)"
	run_failure_webclient_request 403 --method=CONNECT "$TINYPROXY_IP:$TINYPROXY_PORT" "localhost:12345"
	test "$?" = "0" || FAILED=$((FAILED + 1))

	print_test_name "Unavailable backend (expect 502)"
	run_failure_webclient_request 502 "$TINYPROXY_IP:$TINYPROXY_PORT" "http://bogus.invalid"
	test "$?" = "0" || FAILED=$((FAILED + 1))
}

check_ssl_available() {
	if test ! -f "$TINYPROXY_SSL_CERT" ; then
		return 1
	fi
	return 0
}

ssl_basic_test() {
	if ! check_ssl_available; then
		print_subsection_skipped "SSL Basic Tests"
		return
	fi

	print_subsection_header "SSL Basic Tests"

	print_test_name "Direct HTTPS to webserver"
	run_basic_webclient_request "https://$WEBSERVER_IP:$WEBSERVER_SSL_PORT" /
	test "$?" = "0" || FAILED=$((FAILED + 1))

	print_test_name "HTTPS to tinyproxy SSL port (Perl)"
	run_basic_webclient_request "https://$TINYPROXY_IP:$TINYPROXY_SSL_PORT" \
		"http://$WEBSERVER_IP:$WEBSERVER_PORT/"
	test "$?" = "0" || FAILED=$((FAILED + 1))
}

ssl_termination_test() {
	if ! check_ssl_available; then
		print_subsection_skipped "SSL Termination Tests"
		return
	fi

	print_subsection_header "SSL Termination Tests"

	print_test_name "SSL termination (HTTPS→proxy→HTTP) curl"
	run_curl_ssl_request "https://$TINYPROXY_IP:$TINYPROXY_SSL_PORT" \
		"http://$WEBSERVER_IP:$WEBSERVER_PORT/"
	test "$?" = "0" || FAILED=$((FAILED + 1))

	print_test_name "Statspage via SSL curl"
	run_curl_ssl_request "https://$TINYPROXY_IP:$TINYPROXY_SSL_PORT" \
		"http://$TINYPROXY_STATHOST_IP"
	test "$?" = "0" || FAILED=$((FAILED + 1))
}

ssl_reload_test() {
	if ! check_ssl_available; then
		print_subsection_skipped "SSL Reload Tests"
		return
	fi

	print_subsection_header "SSL Certificate Reload Tests"

	print_test_name "SSL before reload"
	run_curl_ssl_request "https://$TINYPROXY_IP:$TINYPROXY_SSL_PORT" \
		"http://$WEBSERVER_IP:$WEBSERVER_PORT/" > /dev/null 2>&1
	if test "$?" != "0" ; then
		print_test_fail "0" "baseline failed"
		FAILED=$((FAILED + 1))
		return
	fi
	print_test_pass

	reload_config
	wait_for_some_seconds 1

	print_test_name "SSL after reload"
	run_curl_ssl_request "https://$TINYPROXY_IP:$TINYPROXY_SSL_PORT" \
		"http://$WEBSERVER_IP:$WEBSERVER_PORT/"
	test "$?" = "0" || FAILED=$((FAILED + 1))
}

ssl_test_suite() {
	if ! check_ssl_available; then
		printf "\n${COLOR_BOLD_YELLOW}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${COLOR_RESET}\n"
		printf "${COLOR_BOLD_YELLOW}  SSL/TLS Test Suite SKIPPED${COLOR_RESET}\n"
		printf "${COLOR_BOLD_YELLOW}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${COLOR_RESET}\n"
		return
	fi

	print_section_header "SSL/TLS Test Suite"

	ssl_basic_test
	ssl_termination_test
	ssl_reload_test

	print_section_header "SSL Test Suite Complete"
}

print_section_header "HTTP Basic Tests"

basic_test
reload_config
basic_test

print_section_header "HTTP Extended Tests"

ext_test

# Run SSL test suite
ssl_test_suite

print_final_summary "$FAILED"

if test "$TINYPROXY_TESTS_WAIT" = "yes"; then
	echo "You can continue using the webserver and tinyproxy."
	 rintf "hit <enter> to stop the servers and exit: "
	read -r READ
    echo "$READ" > /dev/null
fi

stop_tinyproxy
stop_webserver

echo "done"

exit $FAILED
