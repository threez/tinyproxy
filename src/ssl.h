/* tinyproxy - A fast light-weight HTTP proxy
 * Copyright (C) 2000 Robert James Kaes <rjkaes@users.sourceforge.net>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

#ifndef TINYPROXY_SSL_H
#define TINYPROXY_SSL_H

#ifdef SSL_ENABLE

#include <openssl/ssl.h>
#include <openssl/err.h>
#include <sys/types.h>

/*
 * SSL connection wrapper structure
 */
struct ssl_conn_s {
        SSL *ssl;       /* OpenSSL SSL structure */
        int is_ssl;     /* Flag: 0 = plain connection, 1 = SSL connection */
};

/*
 * Initialize the SSL library globally.
 * This should be called once at program startup.
 * Returns 0 on success, -1 on failure.
 */
extern int ssl_init (void);

/*
 * Cleanup the SSL library globally.
 * This should be called once at program shutdown.
 */
extern void ssl_cleanup (void);

/*
 * Create an SSL context from certificate and key files.
 *
 * cert_file: Path to PEM-encoded certificate file
 * key_file: Path to PEM-encoded private key file
 * cipher_suite: Optional cipher suite string (NULL for default)
 *
 * Returns SSL_CTX pointer on success, NULL on failure.
 */
extern SSL_CTX *ssl_context_create (const char *cert_file,
                                    const char *key_file,
                                    const char *cipher_suite);

/*
 * Create an SSL context from certificate and key file descriptors.
 * This is used when running in capsicum mode where file paths cannot be
 * accessed after entering capability mode.
 *
 * cert_fd: File descriptor for PEM-encoded certificate
 * key_fd: File descriptor for PEM-encoded private key
 * cipher_suite: Optional cipher suite string (NULL for default)
 *
 * Returns SSL_CTX pointer on success, NULL on failure.
 */
extern SSL_CTX *ssl_context_create_from_fds (int cert_fd, int key_fd,
                                              const char *cipher_suite);

/*
 * Free an SSL context.
 */
extern void ssl_context_free (SSL_CTX *ctx);

/*
 * Accept an SSL connection on the given file descriptor.
 * Performs the SSL handshake.
 *
 * ssl_conn: SSL connection structure to initialize
 * fd: Socket file descriptor (must be already connected)
 * ctx: SSL context to use
 *
 * Returns 0 on success, -1 on failure.
 */
extern int ssl_accept_connection (struct ssl_conn_s *ssl_conn, int fd,
                                  SSL_CTX *ctx);

/*
 * SSL-aware read function.
 * If ssl_conn->is_ssl is 1, uses SSL_read(), otherwise uses read().
 *
 * ssl_conn: SSL connection structure
 * fd: Socket file descriptor
 * buf: Buffer to read into
 * count: Maximum bytes to read
 *
 * Returns number of bytes read on success, -1 on error.
 */
extern ssize_t ssl_safe_read (struct ssl_conn_s *ssl_conn, int fd,
                              void *buf, size_t count);

/*
 * SSL-aware write function.
 * If ssl_conn->is_ssl is 1, uses SSL_write(), otherwise uses write().
 *
 * ssl_conn: SSL connection structure
 * fd: Socket file descriptor
 * buf: Buffer to write from
 * count: Number of bytes to write
 *
 * Returns number of bytes written on success, -1 on error.
 */
extern ssize_t ssl_safe_write (struct ssl_conn_s *ssl_conn, int fd,
                               const void *buf, size_t count);

/*
 * SSL-aware readline function for reading HTTP headers.
 * Reads a line terminated by \r\n or \n.
 *
 * ssl_conn: SSL connection structure
 * fd: Socket file descriptor
 * whole_buffer: Pointer to buffer pointer (allocated by function)
 *
 * Returns number of bytes read on success (including newline),
 * -1 on error, 0 on EOF.
 */
extern ssize_t ssl_readline (struct ssl_conn_s *ssl_conn, int fd,
                             char **whole_buffer);

/*
 * Close and cleanup an SSL connection.
 * Does nothing if ssl_conn->is_ssl is 0.
 *
 * ssl_conn: SSL connection structure
 */
extern void ssl_connection_close (struct ssl_conn_s *ssl_conn);

#endif /* SSL_ENABLE */

#endif /* TINYPROXY_SSL_H */
