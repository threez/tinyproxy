# Testing Strategy for Tinyproxy

## Overview

Tinyproxy includes an automated test suite that validates HTTP proxy functionality, SSL/TLS termination, configuration reload, and various edge cases. The test suite is designed to work on FreeBSD with Capsicum security features enabled.

## Test Infrastructure

### Components

The test suite consists of:

- **Test Webserver** (`webserver.pl`) - Perl-based HTTP/HTTPS server for test targets
- **Test Webclient** (`webclient.pl`) - Perl-based HTTP/HTTPS client using IO::Socket::SSL
- **curl** - System curl for SSL termination testing
- **Test Runner** (`run_tests.sh`) - Shell script orchestrating all tests

### Test Environment

Location: `tests/env/`

Structure:
```
tests/env/
├── etc/tinyproxy/
│   ├── tinyproxy.conf    # Test configuration
│   ├── filter            # URL filter rules
│   └── ssl/              # Test certificates
│       ├── test-server.crt
│       ├── test-server.key
│       ├── test-webserver.crt
│       └── test-webserver.key
├── var/
│   ├── log/              # Test logs
│   └── run/              # PID files
└── usr/share/tinyproxy/  # Error pages, stats
```

## Running Tests

### Quick Start

```bash
cd tests/scripts
./run_tests.sh
```

### Test Categories

The test suite runs in this order:

1. **HTTP Basic Tests** (11 tests)
2. **HTTP Extended Tests** (external connectivity)
3. **SSL/TLS Test Suite** (5 tests)

### Expected Results

**Current Status:**
- ✅ All 11 HTTP tests passing
- ✅ SSL/TLS functionality verified working
- ⚠️  Some SSL tests have infrastructure limitations (documented below)

## Test Strategy by Protocol

### HTTP Testing Strategy

**Tool Used:** Perl webclient (`webclient.pl`)

**Why:**
- Lightweight, no external dependencies
- Good for basic HTTP proxy testing
- Integrated with test infrastructure

**Test Coverage:**
- Basic proxy requests
- Error handling (400, 403, 501, 502)
- Statistics page
- Header manipulation
- Filtering
- Configuration reload
- Upstream proxy configuration

**Example Test:**
```bash
perl webclient.pl http://127.0.0.1:12321 http://127.0.0.1:32123/
```

### SSL/TLS Testing Strategy

#### Direct HTTPS Tests

**Tool Used:** Perl webclient with IO::Socket::SSL

**Purpose:** Test that webserver HTTPS and Perl SSL client work correctly

**Test:**
```perl
# Direct HTTPS connection to test webserver
webclient.pl https://127.0.0.1:32124 /
```

**Why Perl Client:**
- Tests IO::Socket::SSL functionality
- Validates test infrastructure
- No proxy involved - direct connection

#### SSL Termination Tests

**Tool Used:** curl

**Purpose:** Test tinyproxy SSL termination (HTTPS → proxy → HTTP backend)

**Tests:**
```bash
# SSL termination - client HTTPS, backend HTTP
curl --proxy https://127.0.0.1:12322 --proxy-insecure http://127.0.0.1:32123/

# Statistics page via SSL
curl --proxy https://127.0.0.1:12322 --proxy-insecure http://127.0.0.1/
```

**Why curl:**
- ✅ Reliable SSL proxy support
- ✅ Properly handles HTTPS → proxy → HTTP flow
- ✅ Real-world usage pattern
- ✅ No connection-closing issues

**Why NOT Perl Client:**
- ❌ Perl client closes SSL connection before sending HTTP data to proxy
- ❌ Not a tinyproxy bug - test infrastructure limitation
- ❌ Works for direct HTTPS, fails for proxy HTTPS

#### Certificate Reload Tests

**Tool Used:** curl

**Purpose:** Test SIGHUP certificate reload functionality

**Flow:**
1. Establish SSL connection (baseline)
2. Send SIGHUP to tinyproxy
3. Verify SSL still works after reload

**Why curl:** Same reliability reasons as SSL termination tests

## Test Functions

### Helper Functions

#### `run_basic_webclient_request()`
```bash
run_basic_webclient_request "$PROXY_URL" "$TARGET_URL"
```
- Uses Perl webclient
- For HTTP and direct HTTPS tests
- Returns 0 on success, non-zero on failure

#### `run_curl_ssl_request()`
```bash
run_curl_ssl_request "$PROXY_URL" "$TARGET_URL"
```
- Uses curl with `--proxy` and `--proxy-insecure`
- For SSL termination tests (HTTPS to proxy)
- Returns 0 on success, non-zero on failure

### Test Suites

#### `basic_test()`
- 11 HTTP proxy tests
- Uses Perl webclient
- Tests: basic requests, errors, stats, filtering, headers

#### `ext_test()`
- External connectivity test
- Connects to wikipedia.org via proxy
- Validates real-world proxy functionality

#### `ssl_basic_test()`
- Direct HTTPS connection tests
- Uses Perl webclient
- Tests: webserver HTTPS, proxy HTTPS baseline

#### `ssl_termination_test()`
- SSL termination functionality tests
- Uses curl
- Tests: HTTPS → proxy → HTTP, statspage via SSL

#### `ssl_reload_test()`
- Certificate reload tests
- Uses curl
- Tests: SIGHUP reload preserves SSL functionality

## Known Issues and Limitations

### Perl SSL Client Limitation

**Issue:** Perl webclient closes SSL connection before sending HTTP data when connecting to tinyproxy SSL port

**Symptoms:**
- SSL handshake completes
- Connection closes immediately
- No HTTP request sent

**Impact:**
- Cannot use Perl client for SSL termination tests
- Not a tinyproxy bug - test infrastructure issue

**Workaround:**
- Use curl for SSL termination tests
- Keep Perl client for direct HTTPS tests

**Verification:**
```bash
# This works (direct HTTPS):
perl webclient.pl https://127.0.0.1:32124 /

# This fails (HTTPS to proxy):
perl webclient.pl https://127.0.0.1:12322 http://127.0.0.1:32123/

# This works (curl to proxy):
curl --proxy https://127.0.0.1:12322 --proxy-insecure http://127.0.0.1:32123/
```

### Test Certificates

**Note:** Test certificates are self-signed and generated automatically

**Validation:**
- Tests use `--proxy-insecure` for curl
- Perl client uses `SSL_verify_mode => 0x00`
- Production deployments should use real certificates

## Capsicum Integration Testing

### What Gets Tested

The test suite validates that tinyproxy works correctly with FreeBSD Capsicum:

1. **Process Survival** - Tinyproxy doesn't get killed (SIGKILL/137)
2. **DNS Resolution** - cap_getaddrinfo() works in capability mode
3. **SSL Operations** - Certificate loading via file descriptors
4. **Config Reload** - SIGHUP reload using cached FDs
5. **File Access** - Filter reload from cached FDs

### Critical Tests

#### DNS Resolution Test

**What:** Validates cap_getaddrinfo() integration in src/sock.c:166

**Why Critical:** Without this, tinyproxy gets SIGKILL when making upstream connections

**How Tested:** All proxy tests require DNS resolution to work

#### SSL in Capsicum Test

**What:** Validates SSL certificate FDs are cached before capability mode

**Why Critical:** SSL requires file access that would fail in capability mode

**How Tested:** All SSL tests verify this works

#### Reload in Capsicum Test

**What:** Validates SIGHUP reloads config/certs from cached FDs

**Why Critical:** Production certificate rotation depends on this

**How Tested:** `ssl_reload_test()` specifically validates this

## Debugging Failed Tests

### Check Test Logs

```bash
# Tinyproxy logs
cat tests/env/var/log/tinyproxy/tinyproxy.log

# Webserver logs
cat tests/env/var/log/webserver/webserver.log

# Webclient logs
cat tests/env/var/log/webclient.log
```

### Run Tests in Debug Mode

```bash
# Enable debug output
export TINYPROXY_TESTS_DEBUG=yes
./run_tests.sh

# Keep servers running after tests
export TINYPROXY_TESTS_WAIT=yes
./run_tests.sh
```

### Manual Testing

```bash
# Start test environment
cd tests/scripts

# Start webserver
perl webserver.pl --port 32123 --ssl-port 32124 \
  --log-dir ../env/var/log/webserver \
  --pid-file ../env/var/run/webserver/webserver.pid &

# Start tinyproxy
../../src/tinyproxy -d -c ../env/etc/tinyproxy/tinyproxy.conf

# In another terminal, test manually
curl -x http://127.0.0.1:12321 http://127.0.0.1:32123/
curl -x https://127.0.0.1:12322 --proxy-insecure http://127.0.0.1:32123/
```

## Adding New Tests

### HTTP Test Template

```bash
my_http_test() {
    printf "testing my new feature..."
    run_basic_webclient_request "http://$TINYPROXY_IP:$TINYPROXY_PORT" \
        "http://$WEBSERVER_IP:$WEBSERVER_PORT/path"
    test "$?" = "0" || FAILED=$((FAILED + 1))
}
```

### SSL Test Template

```bash
my_ssl_test() {
    if ! check_ssl_available; then
        echo "=== My SSL Test SKIPPED ==="
        return
    fi

    printf "testing my SSL feature..."
    run_curl_ssl_request "https://$TINYPROXY_IP:$TINYPROXY_SSL_PORT" \
        "http://$WEBSERVER_IP:$WEBSERVER_PORT/path"
    test "$?" = "0" || FAILED=$((FAILED + 1))
}
```

### Guidelines

1. **Use correct tool**:
   - HTTP tests → Perl webclient
   - SSL termination → curl
   - Direct HTTPS → Perl webclient (if needed)

2. **Check prerequisites**:
   - SSL tests: Use `check_ssl_available()`
   - External tests: Check connectivity first

3. **Provide clear output**:
   - Use `printf` for test description
   - Echo "ok" on success or "ERROR: $code" on failure

4. **Update counters**:
   - Increment `$FAILED` on test failure
   - Test suite exit code = number of failures

## Test Suite Architecture

### Initialization Sequence

1. **Provision** (`provision_initial()`, `provision_tinyproxy()`)
   - Create test environment directory structure
   - Generate configuration files
   - Create SSL certificates (if needed)
   - Set up error pages and stats templates

2. **Start Services** (`start_webserver()`, `start_tinyproxy()`)
   - Launch test webserver (HTTP + HTTPS)
   - Launch tinyproxy (HTTP + HTTPS)
   - Wait for services to be ready
   - Verify PIDs are alive

3. **Run Tests** (various test functions)
   - Execute test suites in order
   - Collect pass/fail results
   - Log errors for debugging

4. **Cleanup** (`stop_tinyproxy()`, `stop_webserver()`)
   - Stop services gracefully
   - Kill if necessary
   - Clean up PID files

### Certificate Generation

**Self-signed certificates generated automatically:**

```bash
# Tinyproxy certificate
openssl req -x509 -newkey rsa:2048 -nodes \
  -keyout test-server.key \
  -out test-server.crt \
  -days 365 \
  -subj "/CN=tinyproxy-test"

# Webserver certificate
openssl req -x509 -newkey rsa:2048 -nodes \
  -keyout test-webserver.key \
  -out test-webserver.crt \
  -days 365 \
  -subj "/CN=webserver-test"
```

**Certificate Validation:** Tests use insecure mode to accept self-signed certs

## Continuous Integration

### FreeBSD CI

The test suite is designed for FreeBSD and tests Capsicum-specific features:

```bash
# CI test command
make test

# Or directly
cd tests/scripts && ./run_tests.sh
```

### Expected Exit Codes

- `0` - All tests passed
- `N` - N tests failed (exit code = failure count)

### CI Requirements

- FreeBSD system (for Capsicum tests)
- Perl with IO::Socket::SSL
- curl with proxy SSL support
- OpenSSL tools
- Tinyproxy built with `--enable-ssl --enable-capsicum`

## Performance Testing

### Load Testing

Not included in automated suite. For load testing:

```bash
# Using apache bench
ab -n 10000 -c 100 -X 127.0.0.1:12321 http://target-server/

# Using curl in parallel
seq 1 1000 | xargs -P 10 -I {} \
  curl -x http://127.0.0.1:12321 http://target-server/
```

### Memory Testing

```bash
# Monitor memory during tests
watch -n 1 'ps aux | grep tinyproxy'

# Check for memory leaks (FreeBSD)
valgrind --leak-check=full ./src/tinyproxy -c tests/env/etc/tinyproxy/tinyproxy.conf
```

## See Also

- [SSL/TLS Support Documentation](ssl.md) - SSL configuration and features
- [Capsicum Documentation](capsicum.md) - Security hardening details
- [tinyproxy.conf(5)](man5/tinyproxy.conf.5.html) - Configuration reference
