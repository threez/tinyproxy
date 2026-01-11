# SSL/TLS Support in Tinyproxy

## Overview

Tinyproxy supports SSL/TLS termination, allowing clients to connect to the proxy using HTTPS. The proxy terminates the SSL/TLS connection and forwards requests as plain HTTP to upstream servers.

**Connection Flow:** `Client → HTTPS → Tinyproxy → HTTP → Upstream Server`

## Quick Start

### 1. Generate SSL Certificate

For testing with a self-signed certificate:

```bash
openssl req -x509 -newkey rsa:4096 -nodes \
    -keyout /etc/tinyproxy/server.key \
    -out /etc/tinyproxy/server.crt \
    -days 365 \
    -subj "/CN=proxy.example.com"

# Set secure permissions on private key
chmod 600 /etc/tinyproxy/server.key
```

For production, use a certificate from a trusted CA (e.g., Let's Encrypt).

### 2. Configure Tinyproxy

Add the following directives to `tinyproxy.conf`:

```conf
# Regular HTTP port (optional, can run SSL-only)
Port 8888

# HTTPS port for SSL/TLS connections
SSLPort 8443

# Path to SSL certificate (PEM format)
SSLCertificate "/etc/tinyproxy/server.crt"

# Path to private key (PEM format)
SSLCertificateKey "/etc/tinyproxy/server.key"

# Optional: Custom cipher suite
SSLCipherSuite "HIGH:!aNULL:!MD5:!3DES:!RC4"
```

### 3. Start Tinyproxy

```bash
tinyproxy -c /etc/tinyproxy/tinyproxy.conf
```

### 4. Test SSL Connection

```bash
# Using curl (requires curl 7.52+)
curl -x https://localhost:8443 --proxy-insecure http://example.com

# Using openssl s_client
openssl s_client -connect localhost:8443
```

## Configuration Directives

### SSLPort

**Syntax:** `SSLPort <port>`
**Default:** None (SSL disabled if not specified)
**Example:** `SSLPort 8443`

Specifies the port on which tinyproxy will accept SSL/TLS encrypted connections. If not specified, SSL support is disabled.

### SSLCertificate

**Syntax:** `SSLCertificate <path>`
**Default:** None
**Required:** Yes (if SSLPort is set)
**Example:** `SSLCertificate "/etc/tinyproxy/server.crt"`

Path to the PEM-encoded SSL certificate file. The certificate should contain the server's public certificate.

### SSLCertificateKey

**Syntax:** `SSLCertificateKey <path>`
**Default:** None
**Required:** Yes (if SSLPort is set)
**Example:** `SSLCertificateKey "/etc/tinyproxy/server.key"`

Path to the PEM-encoded private key file. This file should have restrictive permissions (0600) for security.

**Security Note:** Tinyproxy will warn if the private key file has overly permissive permissions (readable by group or others).

### SSLCipherSuite

**Syntax:** `SSLCipherSuite <OpenSSL-cipher-string>`
**Default:** `HIGH:!aNULL:!MD5:!3DES:!RC4`
**Optional:** Yes
**Example:** `SSLCipherSuite "ECDHE-RSA-AES256-GCM-SHA384:ECDHE-RSA-AES128-GCM-SHA256"`

Specifies the cipher suites to use for SSL/TLS connections. Uses OpenSSL cipher string format.

The default cipher suite provides strong security while maintaining reasonable compatibility. Only modify if you have specific security or compatibility requirements.

## Security Features

### Protocol Support

- **TLS 1.2 and TLS 1.3** - Supported and recommended
- **TLS 1.0 and TLS 1.1** - Disabled by default (insecure)
- **SSLv2 and SSLv3** - Disabled by default (insecure)

### Additional Security

- **Server Cipher Preference** - Enabled by default
- **Compression Disabled** - Prevents CRIME vulnerability
- **Certificate Validation** - Certificate and key pair matching verified at startup
- **Permission Checks** - Warns if private key has insecure file permissions

## Certificate Management

### Using Let's Encrypt

```bash
# Obtain certificate using certbot
certbot certonly --standalone -d proxy.example.com

# Configure tinyproxy to use Let's Encrypt certificates
SSLCertificate "/etc/letsencrypt/live/proxy.example.com/fullchain.pem"
SSLCertificateKey "/etc/letsencrypt/live/proxy.example.com/privkey.pem"

# Setup automatic renewal
# Add to crontab: 0 3 * * * certbot renew --post-hook "killall -HUP tinyproxy"
```

### Certificate Reload

Tinyproxy supports reloading certificates without restarting:

```bash
# Send SIGHUP to reload configuration and certificates
killall -HUP tinyproxy
```

The SSL context is recreated with the new certificates, allowing for seamless certificate rotation.

## Mixed HTTP and HTTPS

Tinyproxy can listen on both plain HTTP and HTTPS ports simultaneously:

```conf
# Plain HTTP
Port 8888

# HTTPS
SSLPort 8443
SSLCertificate "/etc/tinyproxy/server.crt"
SSLCertificateKey "/etc/tinyproxy/server.key"
```

This allows clients to choose whether to connect via HTTP or HTTPS.

## Troubleshooting

### SSL Handshake Failed

**Symptom:** Client connections fail with SSL handshake errors

**Solutions:**
- Verify certificate and key files exist and are readable
- Check certificate and key match: `openssl x509 -noout -modulus -in server.crt | openssl md5` should match `openssl rsa -noout -modulus -in server.key | openssl md5`
- Ensure certificate is in PEM format
- Check client supports TLS 1.2 or higher

### Certificate/Key Not Found

**Symptom:** Tinyproxy fails to start with "Failed to load certificate" or "Failed to load private key"

**Solutions:**
- Verify file paths in configuration are correct (use absolute paths)
- Check file permissions allow tinyproxy user to read the files
- Ensure files are in PEM format (not DER or PKCS12)

### Permission Warnings

**Symptom:** Warning about insecure private key permissions

**Solution:**
```bash
chmod 600 /etc/tinyproxy/server.key
chown tinyproxy:tinyproxy /etc/tinyproxy/server.key
```

### Cipher Suite Errors

**Symptom:** SSL handshake fails with "no shared cipher"

**Solutions:**
- Check client supports ciphers in SSLCipherSuite
- Use more permissive cipher suite for compatibility (with security trade-offs)
- Update client to support modern cipher suites

## Performance Considerations

### SSL Overhead

- **Handshake:** ~2-5ms per connection (RSA 2048-bit)
- **Encryption:** ~10-20% CPU overhead (AES-GCM with hardware acceleration)
- **Memory:** ~20KB additional per SSL connection

### Optimization Tips

1. **Use Modern CPUs** - Hardware AES acceleration significantly reduces overhead
2. **Keep Connections Alive** - SSL handshake cost amortized over multiple requests
3. **Monitor Resources** - SSL adds CPU and memory overhead to baseline usage

## Building with SSL Support

SSL support is enabled by default during compilation:

```bash
./configure --enable-ssl
make
make install
```

To disable SSL support at compile time:

```bash
./configure --disable-ssl
make
make install
```

When disabled, all SSL-related code is excluded from the binary.

## Capsicum Integration

Tinyproxy supports FreeBSD's Capsicum capability mode for security hardening. When built with both SSL and Capsicum support (`--enable-ssl --enable-capsicum`), special handling is required for SSL certificate files.

### SSL Certificate Handling in Capsicum Mode

**Certificate File Descriptors:**
- SSL certificate and private key files are opened before entering capability mode
- File descriptors are cached for the lifetime of the process
- Certificate reload via SIGHUP works seamlessly using cached FDs

**Entropy Pre-seeding:**
- OpenSSL entropy pool is pre-seeded before entering capability mode
- Ensures SSL handshakes work correctly after capability restrictions

**Security Benefits:**
- SSL private keys remain protected by Capsicum's file access restrictions
- All SSL operations run with minimal privileges
- Certificate rotation works without requiring file path access

**For complete Capsicum documentation, see [capsicum.md](capsicum.md)**

## Limitations

- **SSL Termination Only** - Tinyproxy terminates SSL from clients but connects to upstream servers via plain HTTP
- **No Client Certificates** - Client certificate authentication (mTLS) is not currently supported
- **No SNI-based Routing** - Single certificate for all connections on SSLPort
- **No CONNECT Inspection** - HTTPS CONNECT tunnels remain encrypted end-to-end (not inspected)

## Integration Example

### Integration with app-burg cert Service

```conf
# Certificates managed by app-burg cert service
SSLCertificate "/var/db/appburg-certs/proxy.crt"
SSLCertificateKey "/var/db/appburg-certs/proxy.key"

# Reload on certificate renewal
# cert service triggers: killall -HUP tinyproxy
```

## See Also

- [tinyproxy.conf(5)](man5/tinyproxy.conf.5.html) - Configuration file documentation
- [OpenSSL Cipher Strings](https://www.openssl.org/docs/man1.1.1/man1/ciphers.html) - Cipher suite syntax
- [Let's Encrypt](https://letsencrypt.org/) - Free SSL/TLS certificates
