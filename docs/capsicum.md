# Capsicum and Casper Integration in Tinyproxy

## Overview

Tinyproxy supports FreeBSD's Capsicum capability mode for security hardening. Capsicum is a lightweight OS capability and sandbox framework that allows applications to enter a restricted execution mode where many system calls and operations are prohibited.

When running in capability mode, tinyproxy operates with minimal privileges, significantly reducing the attack surface if the proxy is compromised.

**Security Model:** After initialization, the process cannot:
- Open new files by path
- Create new processes
- Access the filesystem except via pre-opened file descriptors
- Perform many other privileged operations

## Quick Start

### Building with Capsicum Support

```bash
./configure --enable-capsicum
make
make install
```

### Building with Both SSL and Capsicum

```bash
./configure --enable-ssl --enable-capsicum
make
make install
```

### Verifying Capsicum is Enabled

```bash
tinyproxy -v
```

Look for "Capsicum support" in the features list.

## How Capsicum Works in Tinyproxy

### Initialization Sequence

Tinyproxy enters capability mode in two phases:

#### Phase 1: cap_begin() - Before Daemonization

Called in `main.c` after configuration is loaded but before the daemon starts:

1. **Initialize libcasper** - Opens communication channel to casper daemon
2. **Limit stdio** - Restricts standard input/output/error file descriptors
3. **Open required files** - Opens all files that will be needed later:
   - Configuration file (for SIGHUP reload)
   - SSL certificate (if SSL enabled)
   - SSL private key (if SSL enabled)
   - Filter file (if filtering enabled)

#### Phase 2: cap_start() - Before Main Loop

Called in `child.c` just before accepting connections:

1. **Enter capability mode** - Call `caph_enter_casper()` (point of no return)
2. **Open casper services**:
   - `system.net` - For DNS resolution and network connections
   - `system.syslog` - For syslog logging (if configured)
3. **Configure service limits**:
   - `CAPNET_NAME2ADDR` - Allow DNS name-to-address resolution
   - `CAPNET_CONNECT` - Allow outbound TCP connections
4. **Apply socket capabilities** - Restrict listen sockets to `CAP_ACCEPT`, `CAP_READ`, `CAP_WRITE`, `CAP_EVENT`

### What Happens After cap_start()

Once `cap_start()` completes, the process is in **capability mode** and cannot:

❌ Open files by path (e.g., `open("/path/to/file", ...)` fails with `ECAPMODE`)
❌ Use `fopen()` with file paths
❌ Create new processes (`fork()`, `exec()`)
❌ Access filesystem except through cached file descriptors
❌ Change user/group
❌ Modify system configuration

But it **can**:

✅ Accept connections on listen sockets
✅ Read/write from cached file descriptors
✅ Make outbound connections (via casper `system.net`)
✅ Resolve DNS names (via casper `system.net`)
✅ Log to syslog (via casper `system.syslog`)
✅ Perform all core proxy operations

## File Descriptor Management

### Files Opened Before Capsicum

Tinyproxy opens and caches file descriptors for these files before entering capability mode:

| File | Purpose | When Used | Reload Support |
|------|---------|-----------|----------------|
| **Configuration file** | Main config | Startup & SIGHUP | ✅ Yes (FD-based) |
| **SSL Certificate** | TLS termination | Startup & SIGHUP | ✅ Yes (FD-based) |
| **SSL Private Key** | TLS termination | Startup & SIGHUP | ✅ Yes (FD-based) |
| **Filter file** | URL/host filtering | Startup & SIGHUP | ✅ Yes (FD-based) |
| **Log file** | Logging | Continuous | ✅ Yes (FD stays open) |
| **Listen sockets** | Accept connections | Continuous | N/A (pre-created) |

### File Descriptor Initialization

```c
// In main.c, before cap_begin():

// Open config file
config_file_fd = open(config_file, O_RDONLY);

// Open SSL files (if SSL configured)
ssl_cert_fd = open(config->ssl_cert_file, O_RDONLY);
ssl_key_fd = open(config->ssl_key_file, O_RDONLY);

// Open filter file (if filtering enabled)
filter_file_fd = open(config->filter, O_RDONLY);

// Initialize libcasper
cap_begin();

// ... daemonize, create sockets, drop privileges ...

// In child.c, before main loop:

// Restrict socket capabilities
cap_server_socket(listen_socket_fd);

// Enter capability mode
cap_start(config->syslog);
```

### How FD-based Reload Works

When SIGHUP is received, tinyproxy reloads configuration using cached file descriptors:

```c
// Config file reload:
lseek(config_file_fd, 0, SEEK_SET);       // Rewind to beginning
FILE *fp = fdopen(dup(config_file_fd), "r");  // Create FILE* from dup'd FD
config_parse(fp);                          // Parse config
fclose(fp);                                // Close dup'd FD (original remains)

// Same pattern for SSL certs and filter file
```

**Key Technique:** We `dup()` the file descriptor before `fdopen()` so that `fclose()` only closes the duplicate, leaving the original FD open for future reloads.

## Casper Services

Tinyproxy uses FreeBSD's Casper framework to access restricted functionality from capability mode:

### system.net Service

Provides network-related functionality:

- **DNS Resolution** (`CAPNET_NAME2ADDR`) - Convert hostnames to IP addresses
- **Outbound Connections** (`CAPNET_CONNECT`) - Connect to upstream servers

Used when:
- Resolving upstream proxy hostnames
- Connecting to destination servers
- Looking up DNS for client requests

### system.syslog Service

Provides syslog logging functionality (if `Syslog` is enabled in config).

Used when:
- Logging to syslog instead of a file
- Process cannot directly access `/dev/log` in capability mode

## Configuration Reload (SIGHUP)

### What Can Be Reloaded

When you send `SIGHUP` to tinyproxy in capability mode:

✅ **Configuration file** - All config directives (except file paths)
✅ **SSL certificates** - Certificate rotation for Let's Encrypt, etc.
✅ **Filter file** - Update blocked domains/URLs without restart
✅ **Log file** - Reopen log file for rotation

### What Cannot Be Changed

❌ **Configuration file path** - Set at startup via `-c` flag
❌ **SSL certificate/key paths** - Files opened at startup
❌ **Filter file path** - File opened at startup
❌ **PID file path** - Written once at startup

**Why?** These files were opened before entering capability mode. To change paths, you must restart tinyproxy.

### SIGHUP Reload Sequence

```
1. Signal received by parent process
2. received_sighup flag set to TRUE
3. Child process checks flag in main loop
4. reload_config() called:
   a. Shutdown logging (if file-based)
   b. Read config from config_file_fd
   c. Copy SSL FDs from old config to new config
   d. Create new SSL context from ssl_cert_fd/ssl_key_fd
   e. Free old config (without closing FDs)
   f. Reopen log file
5. filter_reload_from_fd() called:
   a. Destroy old filter list
   b. Read filter from filter_file_fd
   c. Compile new regex patterns
6. received_sighup flag cleared
7. Continue processing with new configuration
```

## Known Limitations

### Features That Don't Work in Capsicum Mode

Due to file access restrictions, these optional features have limitations:

#### Custom Error Pages (ErrorFile directive)

**Problem:** Error page HTML files are opened per-request when sending error responses.

**Behavior:** Falls back to built-in error messages.

**Impact:** Error responses still work, but use hardcoded templates instead of custom HTML.

**Workaround:**
- Use built-in error pages (recommended)
- Disable capsicum if custom error pages are required: `./configure --disable-capsicum`

#### Stats Page (StatFile directive)

**Problem:** Stats page template file is opened per-request when stats URL is accessed.

**Behavior:** Stats page feature does not work.

**Impact:** Cannot access `http://tinyproxy.stats/` (or configured StatHost).

**Workaround:**
- Don't use stats page feature
- Disable capsicum if stats page is required: `./configure --disable-capsicum`
- Use external monitoring instead

### Why These Limitations Exist

**Per-request file access:**
- These files are opened dynamically when needed, not at startup
- ErrorFile can specify different HTML files for each HTTP error code (100+)
- Opening file descriptors for all possible error pages would be complex

**Acceptable trade-offs:**
- Both are optional features
- Built-in fallbacks exist (error messages)
- Core proxy functionality unaffected
- Security benefits outweigh feature loss for most deployments

**Future enhancement:**
- Could pre-load error page templates into memory (Option B)
- Would require moderate code changes
- Can be implemented if demand exists

## Security Benefits

### Attack Surface Reduction

Running in capability mode provides defense-in-depth:

**Before capability mode:**
- Process can open any file the user has access to
- Can create new processes
- Can access full filesystem
- Compromise = full user privileges

**After capability mode:**
- Cannot open new files by path
- Cannot execute programs
- Cannot access filesystem except via cached FDs
- Compromise = limited to network operations

### Real-World Impact

If an attacker exploits a vulnerability in tinyproxy:

**Without Capsicum:**
- Read any file the proxy user can read
- Write to any location the proxy user can write
- Execute arbitrary programs
- Pivot to other services
- Full user-level compromise

**With Capsicum:**
- Cannot read/write arbitrary files
- Cannot execute programs
- Cannot create reverse shells
- Limited to proxying traffic
- Significant containment of damage

### Example Attack Scenarios

**Path Traversal Attack:**
```
Without Capsicum: Attacker reads /etc/passwd
With Capsicum: open() fails with ECAPMODE, attack contained
```

**Remote Code Execution:**
```
Without Capsicum: Attacker spawns /bin/sh
With Capsicum: exec() fails, no shell access
```

**Config File Manipulation:**
```
Without Capsicum: Attacker modifies config to redirect traffic
With Capsicum: Cannot open config file for writing, attack fails
```

## Troubleshooting

### Verifying Capability Mode is Active

Check system logs for:
```
tinyproxy[PID]: entered capability mode
```

### Common Issues

#### tinyproxy fails to start

**Error:** `Failed to communicate with libcasper`

**Cause:** Casper daemon not running or not available

**Solution:**
- Ensure you're on FreeBSD with casper support
- Check if `/usr/libexec/casper/` exists
- Disable capsicum if not needed: `./configure --disable-capsicum`

#### Filter reload doesn't work

**Error:** `Re-reading filter file` appears but filters don't update

**Cause:** filter_file_fd not initialized (filter path changed in config)

**Solution:**
- Restart tinyproxy with new filter path
- Filter file path cannot be changed via SIGHUP in capsicum mode

#### SSL certificate reload fails

**Error:** `Failed to create SSL context`

**Cause:** Certificate file path changed in config

**Solution:**
- Restart tinyproxy with new certificate paths
- Use fixed paths and update certificate content instead

### Debug Build

For debugging capsicum issues:

```bash
./configure --enable-capsicum --enable-debug
make clean && make
```

Check logs for detailed capability mode messages.

## Performance Considerations

### Overhead

**Casper service calls:**
- Minimal overhead (~microseconds per call)
- DNS resolution slightly slower than direct syscalls
- Negligible impact on proxy performance

**File descriptor caching:**
- No overhead - FDs opened once at startup
- SIGHUP reload uses cached FDs efficiently
- No additional memory usage

### Resource Usage

**File descriptors:**
- Base: 1 (config) + listen sockets
- SSL: +2 (certificate + key)
- Filter: +1 (filter file)
- Total: ~5-10 FDs cached

**Memory:**
- Casper services: ~100KB overhead
- No significant increase from FD caching

## Best Practices

### Deployment Recommendations

**DO:**
- ✅ Use fixed paths for config, certs, and filter files
- ✅ Update file contents, not paths, for cert rotation
- ✅ Test SIGHUP reload in staging before production
- ✅ Monitor for "entered capability mode" in logs
- ✅ Use syslog for logging in production

**DON'T:**
- ❌ Don't rely on custom error pages with capsicum
- ❌ Don't change file paths in config and expect SIGHUP to work
- ❌ Don't use stats page feature with capsicum
- ❌ Don't assume all features work identically with/without capsicum

### Certificate Rotation

For Let's Encrypt or other automated cert renewal:

```bash
# Good: Update cert content, send SIGHUP
certbot renew --deploy-hook "killall -HUP tinyproxy"

# Bad: Change cert path in config
# This won't work - paths locked at startup
```

### Filter Management

```bash
# Update filter file content
echo "badsite.com" >> /etc/tinyproxy/filter

# Reload filters
killall -HUP tinyproxy

# Works! File content updated, FD remains valid
```

## Integration with app-burg

When using tinyproxy with app-burg's certificate management:

```conf
# In tinyproxy.conf
SSLCertificate "/var/db/appburg-certs/proxy.crt"
SSLCertificateKey "/var/db/appburg-certs/proxy.key"
```

The app-burg cert service can:
1. Update certificate files at fixed paths
2. Send SIGHUP to tinyproxy
3. Tinyproxy reloads from ssl_cert_fd/ssl_key_fd
4. Zero downtime certificate rotation

## Technical Reference

### Capability Rights Applied

**Server listen sockets:**
```c
cap_rights_init(&rights, CAP_ACCEPT, CAP_EVENT, CAP_READ, CAP_WRITE);
```

- `CAP_ACCEPT` - Accept new connections
- `CAP_EVENT` - Use in poll/select/kqueue
- `CAP_READ` - Read from socket
- `CAP_WRITE` - Write to socket

**File descriptors (config/certs/filter):**
- `O_RDONLY` - Read-only access
- No write capabilities
- Cannot be used to modify files

### Casper Communication

```c
// Open casper channel
cap_channel_t *cap_in = cap_init();

// Get system.net service
cap_channel_t *cap_net = cap_service_open(cap_in, "system.net");

// Configure limits
cap_net_limit_t *limit = cap_net_limit_init(cap_net,
                            CAPNET_NAME2ADDR | CAPNET_CONNECT);
cap_net_limit(limit);
```

### Source Code References

**Capsicum initialization:**
- `src/cap.h` - Capsicum wrapper declarations
- `src/cap.c` - Capsicum implementation
- `src/main.c:466-493` - File descriptor initialization
- `src/child.c:96-102` - Capability mode entry

**FD-based reload:**
- `src/conf.c:534-608` - Config reload from FD
- `src/ssl.c:244-400` - SSL context from FD
- `src/filter.c:159-229` - Filter reload from FD

## See Also

- [SSL/TLS Support Documentation](ssl.md) - SSL integration with capsicum
- [FreeBSD Capsicum Manual](https://man.freebsd.org/capsicum(4))
- [Casper Documentation](https://man.freebsd.org/casper(3))
- [tinyproxy.conf(5)](man5/tinyproxy.conf.5.html) - Configuration reference
