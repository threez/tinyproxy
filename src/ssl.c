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

/* SSL/TLS abstraction layer for tinyproxy */

#include "main.h"

#ifdef SSL_ENABLE

#include "ssl.h"
#include "log.h"
#include "heap.h"
#include "network.h"

#include <openssl/ssl.h>
#include <openssl/err.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>
#include <openssl/bio.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

/*
 * Initialize the SSL library globally.
 */
int
ssl_init (void)
{
#if OPENSSL_VERSION_NUMBER < 0x10100000L
        SSL_library_init ();
        SSL_load_error_strings ();
        OpenSSL_add_all_algorithms ();
#else
        /* OpenSSL 1.1.0+ initializes automatically */
        OPENSSL_init_ssl (0, NULL);
#endif

        log_message (LOG_INFO, "SSL library initialized");
        return 0;
}

/*
 * Cleanup the SSL library globally.
 */
void
ssl_cleanup (void)
{
#if OPENSSL_VERSION_NUMBER < 0x10100000L
        ERR_free_strings ();
        EVP_cleanup ();
#endif

        log_message (LOG_INFO, "SSL library cleaned up");
}

/*
 * Log OpenSSL error messages
 */
static void
ssl_log_errors (const char *prefix)
{
        unsigned long err;
        char errbuf[256];

        while ((err = ERR_get_error ()) != 0) {
                ERR_error_string_n (err, errbuf, sizeof (errbuf));
                log_message (LOG_ERR, "%s: %s", prefix, errbuf);
        }
}

/*
 * Check file permissions and warn if private key is too permissive
 */
static void
ssl_check_key_permissions (const char *key_file)
{
        struct stat st;

        if (stat (key_file, &st) == 0) {
                if (st.st_mode & (S_IRWXG | S_IRWXO)) {
                        log_message (LOG_WARNING,
                                    "Private key file %s has insecure permissions (%o). "
                                    "Recommend setting to 0600.",
                                    key_file, st.st_mode & 0777);
                }
        }
}

/*
 * Check certificate expiration and warn if expiring soon
 */
/* Certificate expiry checking - disabled for compatibility */
/*
static void
ssl_check_cert_expiry (X509 *cert)
{
        ASN1_TIME *not_after;
        int days, seconds;

        if (!cert)
                return;

        not_after = X509_get0_notAfter (cert);
        if (!not_after)
                return;

        if (ASN1_TIME_diff (&days, &seconds, NULL, not_after)) {
                if (days < 30 && days >= 0) {
                        log_message (LOG_WARNING,
                                    "SSL certificate expires in %d days",
                                    days);
                } else if (days < 0) {
                        log_message (LOG_ERR,
                                    "SSL certificate has expired");
                }
        }
}
*/

/*
 * Create an SSL context from certificate and key files.
 */
SSL_CTX *
ssl_context_create (const char *cert_file, const char *key_file,
                   const char *cipher_suite)
{
        SSL_CTX *ctx;
        X509 *cert;
        long options;

        assert (cert_file != NULL);
        assert (key_file != NULL);

        /* Check key file permissions */
        ssl_check_key_permissions (key_file);

        /* Create SSL context */
#if OPENSSL_VERSION_NUMBER < 0x10100000L
        ctx = SSL_CTX_new (SSLv23_server_method ());
#else
        ctx = SSL_CTX_new (TLS_server_method ());
#endif

        if (!ctx) {
                ssl_log_errors ("Failed to create SSL context");
                return NULL;
        }

        /* Set security options */
        options = SSL_OP_NO_SSLv2 | SSL_OP_NO_SSLv3 | SSL_OP_NO_TLSv1 |
                 SSL_OP_NO_TLSv1_1 | SSL_OP_NO_COMPRESSION |
                 SSL_OP_CIPHER_SERVER_PREFERENCE;

#ifdef SSL_OP_NO_RENEGOTIATION
        options |= SSL_OP_NO_RENEGOTIATION;
#endif

        SSL_CTX_set_options (ctx, options);

        /* Set cipher suite */
        if (cipher_suite && *cipher_suite) {
                if (!SSL_CTX_set_cipher_list (ctx, cipher_suite)) {
                        log_message (LOG_ERR,
                                    "Failed to set cipher suite: %s",
                                    cipher_suite);
                        ssl_log_errors ("SSL_CTX_set_cipher_list");
                        SSL_CTX_free (ctx);
                        return NULL;
                }
                log_message (LOG_INFO, "Using cipher suite: %s", cipher_suite);
        } else {
                /* Use strong default ciphers */
                SSL_CTX_set_cipher_list (ctx, "HIGH:!aNULL:!MD5:!3DES:!RC4");
                log_message (LOG_INFO,
                            "Using default cipher suite: HIGH:!aNULL:!MD5:!3DES:!RC4");
        }

        /* Load certificate */
        if (SSL_CTX_use_certificate_file (ctx, cert_file,
                                         SSL_FILETYPE_PEM) != 1) {
                log_message (LOG_ERR,
                            "Failed to load certificate from %s",
                            cert_file);
                ssl_log_errors ("SSL_CTX_use_certificate_file");
                SSL_CTX_free (ctx);
                return NULL;
        }

        log_message (LOG_INFO, "Loaded SSL certificate from %s", cert_file);

        /* Check certificate expiry - skip for now as function may not be available */
        /* cert = SSL_CTX_get0_certificate (ctx);
        ssl_check_cert_expiry (cert); */

        /* Load private key */
        if (SSL_CTX_use_PrivateKey_file (ctx, key_file,
                                        SSL_FILETYPE_PEM) != 1) {
                log_message (LOG_ERR,
                            "Failed to load private key from %s",
                            key_file);
                ssl_log_errors ("SSL_CTX_use_PrivateKey_file");
                SSL_CTX_free (ctx);
                return NULL;
        }

        log_message (LOG_INFO, "Loaded SSL private key from %s", key_file);

        /* Verify that the certificate and private key match */
        if (SSL_CTX_check_private_key (ctx) != 1) {
                log_message (LOG_ERR,
                            "Private key does not match certificate");
                ssl_log_errors ("SSL_CTX_check_private_key");
                SSL_CTX_free (ctx);
                return NULL;
        }

        log_message (LOG_INFO, "SSL certificate and key verified successfully");

        return ctx;
}

/*
 * Create an SSL context from certificate and key file descriptors.
 * This is used when running in capsicum mode where file paths cannot be
 * accessed after entering capability mode.
 */
SSL_CTX *
ssl_context_create_from_fds (int cert_fd, int key_fd,
                             const char *cipher_suite)
{
        SSL_CTX *ctx;
        BIO *cert_bio = NULL, *key_bio = NULL;
        X509 *cert = NULL;
        EVP_PKEY *pkey = NULL;
        long options;
        char buf[8192];
        ssize_t nread;
        int ret;

        assert (cert_fd >= 0);
        assert (key_fd >= 0);

        /* Create SSL context */
#if OPENSSL_VERSION_NUMBER < 0x10100000L
        ctx = SSL_CTX_new (SSLv23_server_method ());
#else
        ctx = SSL_CTX_new (TLS_server_method ());
#endif

        if (!ctx) {
                ssl_log_errors ("Failed to create SSL context");
                return NULL;
        }

        /* Set security options */
        options = SSL_OP_NO_SSLv2 | SSL_OP_NO_SSLv3 | SSL_OP_NO_TLSv1 |
                 SSL_OP_NO_TLSv1_1 | SSL_OP_NO_COMPRESSION |
                 SSL_OP_CIPHER_SERVER_PREFERENCE;

#ifdef SSL_OP_NO_RENEGOTIATION
        options |= SSL_OP_NO_RENEGOTIATION;
#endif

        SSL_CTX_set_options (ctx, options);

        /* Set cipher suite */
        if (cipher_suite && *cipher_suite) {
                if (!SSL_CTX_set_cipher_list (ctx, cipher_suite)) {
                        log_message (LOG_ERR,
                                    "Failed to set cipher suite: %s",
                                    cipher_suite);
                        ssl_log_errors ("SSL_CTX_set_cipher_list");
                        SSL_CTX_free (ctx);
                        return NULL;
                }
                log_message (LOG_INFO, "Using cipher suite: %s", cipher_suite);
        } else {
                /* Use strong default ciphers */
                SSL_CTX_set_cipher_list (ctx, "HIGH:!aNULL:!MD5:!3DES:!RC4");
                log_message (LOG_INFO,
                            "Using default cipher suite: HIGH:!aNULL:!MD5:!3DES:!RC4");
        }

        /* Load certificate from file descriptor */
        cert_bio = BIO_new (BIO_s_mem ());
        if (!cert_bio) {
                log_message (LOG_ERR, "Failed to create BIO for certificate");
                ssl_log_errors ("BIO_new");
                SSL_CTX_free (ctx);
                return NULL;
        }

        /* Read certificate from FD into BIO */
        lseek (cert_fd, 0, SEEK_SET);
        while ((nread = read (cert_fd, buf, sizeof (buf))) > 0) {
                BIO_write (cert_bio, buf, nread);
        }
        if (nread < 0) {
                log_message (LOG_ERR, "Failed to read certificate from FD: %s",
                            strerror (errno));
                BIO_free (cert_bio);
                SSL_CTX_free (ctx);
                return NULL;
        }

        /* Parse certificate */
        cert = PEM_read_bio_X509 (cert_bio, NULL, NULL, NULL);
        BIO_free (cert_bio);
        if (!cert) {
                log_message (LOG_ERR, "Failed to parse certificate from FD");
                ssl_log_errors ("PEM_read_bio_X509");
                SSL_CTX_free (ctx);
                return NULL;
        }

        /* Use certificate */
        ret = SSL_CTX_use_certificate (ctx, cert);
        X509_free (cert);
        if (ret != 1) {
                log_message (LOG_ERR, "Failed to use certificate from FD");
                ssl_log_errors ("SSL_CTX_use_certificate");
                SSL_CTX_free (ctx);
                return NULL;
        }

        log_message (LOG_INFO, "Loaded SSL certificate from FD %d", cert_fd);

        /* Load private key from file descriptor */
        key_bio = BIO_new (BIO_s_mem ());
        if (!key_bio) {
                log_message (LOG_ERR, "Failed to create BIO for private key");
                ssl_log_errors ("BIO_new");
                SSL_CTX_free (ctx);
                return NULL;
        }

        /* Read key from FD into BIO */
        lseek (key_fd, 0, SEEK_SET);
        while ((nread = read (key_fd, buf, sizeof (buf))) > 0) {
                BIO_write (key_bio, buf, nread);
        }
        if (nread < 0) {
                log_message (LOG_ERR, "Failed to read private key from FD: %s",
                            strerror (errno));
                BIO_free (key_bio);
                SSL_CTX_free (ctx);
                return NULL;
        }

        /* Parse private key */
        pkey = PEM_read_bio_PrivateKey (key_bio, NULL, NULL, NULL);
        BIO_free (key_bio);
        if (!pkey) {
                log_message (LOG_ERR, "Failed to parse private key from FD");
                ssl_log_errors ("PEM_read_bio_PrivateKey");
                SSL_CTX_free (ctx);
                return NULL;
        }

        /* Use private key */
        ret = SSL_CTX_use_PrivateKey (ctx, pkey);
        EVP_PKEY_free (pkey);
        if (ret != 1) {
                log_message (LOG_ERR, "Failed to use private key from FD");
                ssl_log_errors ("SSL_CTX_use_PrivateKey");
                SSL_CTX_free (ctx);
                return NULL;
        }

        log_message (LOG_INFO, "Loaded SSL private key from FD %d", key_fd);

        /* Verify that the certificate and private key match */
        if (SSL_CTX_check_private_key (ctx) != 1) {
                log_message (LOG_ERR,
                            "Private key does not match certificate");
                ssl_log_errors ("SSL_CTX_check_private_key");
                SSL_CTX_free (ctx);
                return NULL;
        }

        log_message (LOG_INFO, "SSL certificate and key verified successfully");

        return ctx;
}

/*
 * Free an SSL context.
 */
void
ssl_context_free (SSL_CTX *ctx)
{
        if (ctx) {
                SSL_CTX_free (ctx);
        }
}

/*
 * Accept an SSL connection on the given file descriptor.
 */
int
ssl_accept_connection (struct ssl_conn_s *ssl_conn, int fd, SSL_CTX *ctx)
{
        int ret;
        int ssl_err;

        assert (ssl_conn != NULL);
        assert (fd >= 0);
        assert (ctx != NULL);

        debugf("ssl_accept_connection: starting SSL handshake on fd=%d\n", fd);

        /* Create SSL structure */
        ssl_conn->ssl = SSL_new (ctx);
        if (!ssl_conn->ssl) {
                debugf("ssl_accept_connection: SSL_new() failed on fd=%d\n", fd);
                log_message (LOG_ERR, "Failed to create SSL structure");
                ssl_log_errors ("SSL_new");
                return -1;
        }

        /* Bind SSL to socket */
        if (!SSL_set_fd (ssl_conn->ssl, fd)) {
                log_message (LOG_ERR, "Failed to bind SSL to socket fd %d", fd);
                ssl_log_errors ("SSL_set_fd");
                SSL_free (ssl_conn->ssl);
                ssl_conn->ssl = NULL;
                return -1;
        }

        /* Perform SSL handshake */
        debugf("ssl_accept_connection: calling SSL_accept() on fd=%d\n", fd);
        ret = SSL_accept (ssl_conn->ssl);
        if (ret != 1) {
                ssl_err = SSL_get_error (ssl_conn->ssl, ret);
                debugf("ssl_accept_connection: SSL_accept() failed on fd=%d, ret=%d, ssl_err=%d\n",
                       fd, ret, ssl_err);

                switch (ssl_err) {
                case SSL_ERROR_ZERO_RETURN:
                        log_message (LOG_INFO,
                                    "SSL handshake failed: connection closed");
                        break;
                case SSL_ERROR_WANT_READ:
                case SSL_ERROR_WANT_WRITE:
                        log_message (LOG_ERR,
                                    "SSL handshake failed: non-blocking I/O not supported");
                        break;
                case SSL_ERROR_SYSCALL:
                        if (ERR_peek_error () == 0) {
                                if (ret == 0) {
                                        log_message (LOG_INFO,
                                                    "SSL handshake failed: EOF");
                                } else {
                                        log_message (LOG_ERR,
                                                    "SSL handshake failed: I/O error");
                                }
                        } else {
                                log_message (LOG_ERR,
                                            "SSL handshake failed: syscall error");
                                ssl_log_errors ("SSL_accept");
                        }
                        break;
                case SSL_ERROR_SSL:
                        log_message (LOG_ERR,
                                    "SSL handshake failed: protocol error");
                        ssl_log_errors ("SSL_accept");
                        break;
                default:
                        log_message (LOG_ERR,
                                    "SSL handshake failed: unknown error %d",
                                    ssl_err);
                        ssl_log_errors ("SSL_accept");
                        break;
                }

                SSL_free (ssl_conn->ssl);
                ssl_conn->ssl = NULL;
                return -1;
        }

        debugf("ssl_accept_connection: SSL handshake successful on fd=%d\n", fd);
        return 0;
}

/*
 * SSL-aware read function.
 */
ssize_t
ssl_safe_read (struct ssl_conn_s *ssl_conn, int fd, void *buf, size_t count)
{
        int ret;
        int ssl_err;

        assert (ssl_conn != NULL);
        assert (fd >= 0);
        assert (buf != NULL);
        assert (count > 0);

        /* If not SSL, use regular read */
        if (!ssl_conn->is_ssl || !ssl_conn->ssl) {
                return safe_read (fd, buf, count);
        }

        /* SSL read */
        ret = SSL_read (ssl_conn->ssl, buf, count);
        if (ret > 0) {
                return ret;
        }

        /* Handle SSL errors */
        ssl_err = SSL_get_error (ssl_conn->ssl, ret);

        switch (ssl_err) {
        case SSL_ERROR_ZERO_RETURN:
                /* Clean shutdown */
                return 0;

        case SSL_ERROR_WANT_READ:
        case SSL_ERROR_WANT_WRITE:
                /* Non-blocking I/O - should not happen with blocking sockets */
                errno = EAGAIN;
                return -1;

        case SSL_ERROR_SYSCALL:
                if (ERR_peek_error () == 0) {
                        if (ret == 0) {
                                /* EOF */
                                return 0;
                        } else {
                                /* I/O error - errno is already set */
                                return -1;
                        }
                }
                ssl_log_errors ("SSL_read");
                errno = EIO;
                return -1;

        case SSL_ERROR_SSL:
                ssl_log_errors ("SSL_read");
                errno = EIO;
                return -1;

        default:
                log_message (LOG_ERR, "SSL_read: unknown error %d", ssl_err);
                errno = EIO;
                return -1;
        }
}

/*
 * SSL-aware write function.
 */
ssize_t
ssl_safe_write (struct ssl_conn_s *ssl_conn, int fd, const void *buf,
               size_t count)
{
        int ret;
        int ssl_err;
        size_t bytestowrite;
        const char *buffer = buf;
        size_t written = 0;

        assert (ssl_conn != NULL);
        assert (fd >= 0);
        assert (buf != NULL);
        assert (count > 0);

        /* If not SSL, use regular write */
        if (!ssl_conn->is_ssl || !ssl_conn->ssl) {
                return safe_write (fd, buf, count);
        }

        /* SSL write - send all data */
        bytestowrite = count;

        while (bytestowrite > 0) {
                ret = SSL_write (ssl_conn->ssl, buffer, bytestowrite);

                if (ret > 0) {
                        written += ret;
                        buffer += ret;
                        bytestowrite -= ret;
                        continue;
                }

                /* Handle SSL errors */
                ssl_err = SSL_get_error (ssl_conn->ssl, ret);

                switch (ssl_err) {
                case SSL_ERROR_WANT_READ:
                case SSL_ERROR_WANT_WRITE:
                        /* Non-blocking I/O - should not happen */
                        errno = EAGAIN;
                        return -1;

                case SSL_ERROR_SYSCALL:
                        if (ERR_peek_error () == 0) {
                                /* I/O error - errno is already set */
                                return -1;
                        }
                        ssl_log_errors ("SSL_write");
                        errno = EIO;
                        return -1;

                case SSL_ERROR_SSL:
                        ssl_log_errors ("SSL_write");
                        errno = EIO;
                        return -1;

                case SSL_ERROR_ZERO_RETURN:
                        /* Connection closed */
                        errno = EPIPE;
                        return -1;

                default:
                        log_message (LOG_ERR,
                                    "SSL_write: unknown error %d",
                                    ssl_err);
                        errno = EIO;
                        return -1;
                }
        }

        return written;
}

/*
 * SSL-aware readline function for reading HTTP headers.
 * This is a simple implementation that reads one byte at a time.
 * It's not efficient but works for header reading which is infrequent.
 */
ssize_t
ssl_readline (struct ssl_conn_s *ssl_conn, int fd, char **whole_buffer)
{
        char buffer[1024];
        char *ptr = buffer;
        ssize_t total = 0;
        ssize_t ret;
        char c;

        assert (ssl_conn != NULL);
        assert (fd >= 0);
        assert (whole_buffer != NULL);

        *whole_buffer = NULL;

        /* Read one character at a time until we hit newline */
        while (total < (ssize_t) sizeof (buffer) - 1) {
                ret = ssl_safe_read (ssl_conn, fd, &c, 1);

                if (ret < 0) {
                        return -1;
                } else if (ret == 0) {
                        /* EOF */
                        break;
                }

                *ptr++ = c;
                total++;

                if (c == '\n') {
                        break;
                }
        }

        /* Null terminate */
        *ptr = '\0';

        if (total > 0) {
                *whole_buffer = safestrdup (buffer);
                if (!*whole_buffer) {
                        log_message (LOG_ERR, "Out of memory in ssl_readline");
                        return -1;
                }
                return total;
        }

        return 0;
}

/*
 * Close and cleanup an SSL connection.
 */
void
ssl_connection_close (struct ssl_conn_s *ssl_conn)
{
        if (!ssl_conn || !ssl_conn->is_ssl || !ssl_conn->ssl)
                return;

        /* Attempt clean shutdown */
        SSL_shutdown (ssl_conn->ssl);

        /* Free SSL structure */
        SSL_free (ssl_conn->ssl);

        ssl_conn->ssl = NULL;
        ssl_conn->is_ssl = 0;
}

#endif /* SSL_ENABLE */
