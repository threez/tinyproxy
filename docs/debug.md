# Debug Output

Tinyproxy supports runtime debug output to help troubleshoot configuration and operational issues.

## Usage

Enable debug output using the `-D` command-line flag:

```bash
tinyproxy -d -D -c /path/to/tinyproxy.conf
```

## Command-Line Options

- `-d` - Do not daemonize (run in foreground)
- `-D` - Enable debug output to stderr

Both flags are typically used together for debugging, as daemonizing would hide stderr output.

## Debug Output

When enabled with `-D`, tinyproxy outputs detailed diagnostic information including:

**Startup and Configuration:**
- Configuration loading and parsing
- SSL/TLS certificate and key file operations
- Capsicum mode file descriptor management
- SSL context creation
- Configuration reload operations

**Connection Handling:**
- Client connection acceptance (file descriptors)
- Thread creation for each connection
- SSL handshake initiation and completion
- Peer address information

**Request Processing:**
- HTTP request line parsing
- Client header reading
- Upstream proxy vs. direct connection decision
- Server connection establishment
- Client and server header processing
- Relay loop start and completion

**SSL Operations:**
- SSL handshake steps and status
- SSL context creation from file descriptors
- SSL operation failures with error codes

All debug messages are prefixed with `DEBUG:` and written to stderr.

## Example

```bash
# Normal operation (no debug output)
$ tinyproxy -d -c tinyproxy.conf

# With debug output
$ tinyproxy -d -D -c tinyproxy.conf
DEBUG: After getopt loop, config_file=tinyproxy.conf, daemonized=0
DEBUG: Initializing SSL FDs to -1
DEBUG: Before reload_config(0)
DEBUG: reload_config() entry, reload_logging=0
DEBUG: Using FD-based config reload (capsicum mode)
...

# Example of full request cycle debug output:
DEBUG: accept() returned fd=12 from listenfd=8
DEBUG: Starting thread to handle connection on fd=12
DEBUG: handle_connection: fd=12 peer=127.0.0.1
DEBUG: Reading request line from fd=12
DEBUG: Request line: GET http://example.com/ HTTP/1.1
DEBUG: Reading client headers from fd=12
DEBUG: Connecting directly to example.com:80
DEBUG: Successfully connected to example.com:80 on server_fd=13
DEBUG: Processing client headers for fd=12
DEBUG: Processing server headers for fd=12
DEBUG: Starting relay loop: client_fd=12 <-> server_fd=13
DEBUG: Relay loop finished for client_fd=12
```

## Build Configuration

The debug system supports two build modes controlled by the `--enable-debug` configure option:

### Production Build (default)

```bash
./configure
make
```

In production builds:
- The `-D` flag is accepted but has no effect
- `debugf()` compiles to an empty stub function
- Debug calls are optimized away by the compiler
- Smaller binary size (no debug code included)

### Development Build

```bash
./configure --enable-debug
make
```

In development builds:
- The `-D` flag enables actual debug output
- `debugf()` outputs messages prefixed with `DEBUG:` to stderr
- Full diagnostic information is available
- Larger binary with debug instrumentation

## Implementation

The debug system uses a global `debug_enabled` flag controlled by the `-D` option. Debug statements use the `debugf()` function from `log.h`.

**Compile-time behavior:**
- When built without `--enable-debug`, NDEBUG is defined and `debugf()` is compiled as an empty stub
- When built with `--enable-debug`, NDEBUG is not defined and `debugf()` produces actual output

**Runtime behavior:**
- The `-D` flag sets the `debug_enabled` variable
- Only when both conditions are met (built with `--enable-debug` AND `-D` flag) will debug output appear

This design allows debug instrumentation to remain in the code without any performance or binary size impact in production builds.
