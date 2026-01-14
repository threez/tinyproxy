/* tinyproxy - A fast light-weight HTTP proxy
 *
 * Copyright (C) 1998 Steven Young <sdyoung@miranda.org>
 * Copyright (C) 1998-2002 Robert James Kaes <rjkaes@users.sourceforge.net>
 * Copyright (C) 2000 Chris Lightfoot <chris@ex-parrot.com>
 * Copyright (C) 2009-2010 Mukund Sivaraman <muks@banu.com>
 * Copyright (C) 2009-2010 Michael Adam <obnox@samba.org>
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

/* The initialize routine. Basically sets up all the initial stuff (logfile,
 * listening socket, config options, etc.) and then sits there and loops
 * over the new connections until the daemon is closed. Also has additional
 * functions to handle the "user friendly" aspects of a program (usage,
 * stats, etc.) Like any good program, most of the work is actually done
 * elsewhere.
 */

#include "main.h"

#include "anonymous.h"
#include "buffer.h"
#include "conf.h"
#include "daemon.h"
#include "heap.h"
#include "filter.h"
#include "child.h"
#include "loop.h"
#include "log.h"
#include "reqs.h"
#include "sock.h"
#include "stats.h"
#include "utils.h"
#include "cap.h"

#ifdef SSL_ENABLE
#include "ssl.h"
#include <openssl/rand.h>
#endif

/*
 * Global Structures
 */
struct config_s *config;
static struct config_s configs[2];
static const char* config_file;
unsigned int received_sighup = FALSE;   /* boolean */
unsigned int debug_enabled = FALSE;     /* boolean - runtime debug flag */

#ifdef WITH_CASPER
cap_rights_t rights;
cap_channel_t *cap_net = NULL, *cap_log = NULL, *cap_in = NULL;
cap_net_limit_t *limit = NULL;
static int config_file_fd = -1;  /* FD for config file (capsicum mode) */
#ifdef FILTER_ENABLE
int filter_file_fd = -1;  /* FD for filter file (capsicum mode) - exported */
#endif
#endif /* ifdef WITH_CASPER */

static struct config_s*
get_next_config(void)
{
        if (config == &configs[0]) return &configs[1];
        return &configs[0];
}

/*
 * Handle a signal
 */
static void
takesig (int sig)
{
        pid_t pid;
        int status;

        switch (sig) {
        case SIGUSR1:
        case SIGHUP:
                received_sighup = TRUE;
                break;

        case SIGINT:
        case SIGTERM:
                config->quit = TRUE;
                break;

        case SIGCHLD:
                while ((pid = waitpid (-1, &status, WNOHANG)) > 0) ;
                break;
        }

        return;
}

/*
 * Display the version information for the user.
 */
static void
display_version (void)
{
        printf ("%s %s\n", PACKAGE, VERSION);
}

/*
 * Display usage to the user.
 */
static void
display_usage (void)
{
        int features = 0;

        printf ("Usage: %s [options]\n", PACKAGE);
        printf ("\n"
                "Options are:\n"
                "  -d        Do not daemonize (run in foreground).\n"
                "  -D        Enable debug output to stderr.\n"
                "  -c FILE   Use an alternate configuration file.\n"
                "  -h        Display this usage information.\n"
                "  -v        Display version information.\n");

        /* Display the modes compiled into tinyproxy */
        printf ("\nFeatures compiled in:\n");

#ifdef XTINYPROXY_ENABLE
        printf ("    XTinyproxy header\n");
        features++;
#endif /* XTINYPROXY */

#ifdef FILTER_ENABLE
        printf ("    Filtering\n");
        features++;
#endif /* FILTER_ENABLE */

#ifndef NDEBUG
        printf ("    Debugging code\n");
        features++;
#endif /* NDEBUG */

#ifdef TRANSPARENT_PROXY
        printf ("    Transparent proxy support\n");
        features++;
#endif /* TRANSPARENT_PROXY */

#ifdef REVERSE_SUPPORT
        printf ("    Reverse proxy support\n");
        features++;
#endif /* REVERSE_SUPPORT */

#ifdef UPSTREAM_SUPPORT
        printf ("    Upstream proxy support\n");
        features++;
#endif /* UPSTREAM_SUPPORT */

#ifdef SSL_ENABLE
        printf ("    SSL/TLS support\n");
        features++;
#endif /* SSL_ENABLE */

#ifdef WITH_CASPER
        printf ("    Capsicum support\n");
        features++;
#endif /* WITH_CASPER */

        if (0 == features)
                printf ("    None\n");

        printf ("\n"
                "For support and bug reporting instructions, please visit\n"
                "<https://tinyproxy.github.io/>.\n");
}

static int
get_id (char *str)
{
        char *tstr;

        if (str == NULL)
                return -1;

        tstr = str;
        while (*tstr != 0) {
                if (!isdigit (*tstr))
                        return -1;
                tstr++;
        }

        return atoi (str);
}

/**
 * change_user:
 * @program: The name of the program. Pass argv[0] here.
 *
 * This function tries to change UID and GID to the ones specified in
 * the config file. This function is typically called during
 * initialization when the effective user is root.
 **/
static void
change_user (const char *program)
{
        if (config->group && strlen (config->group) > 0) {
                int gid = get_id (config->group);

                if (gid < 0) {
                        struct group *thisgroup = getgrnam (config->group);

                        if (!thisgroup) {
                                fprintf (stderr,
                                         "%s: Unable to find group \"%s\".\n",
                                         program, config->group);
                                exit (EX_NOUSER);
                        }

                        gid = thisgroup->gr_gid;
                }

                if (setgid (gid) < 0) {
                        fprintf (stderr,
                                 "%s: Unable to change to group \"%s\".\n",
                                 program, config->group);
                        exit (EX_NOPERM);
                }

#ifdef HAVE_SETGROUPS
                /* Drop all supplementary groups, otherwise these are inherited from the calling process */
                if (setgroups (0, NULL) < 0) {
                        fprintf (stderr,
                                 "%s: Unable to drop supplementary groups.\n",
                                 program);
                        exit (EX_NOPERM);
                }
#endif

                log_message (LOG_INFO, "Now running as group \"%s\".",
                             config->group);
        }

        if (config->user && strlen (config->user) > 0) {
                int uid = get_id (config->user);

                if (uid < 0) {
                        struct passwd *thisuser = getpwnam (config->user);

                        if (!thisuser) {
                                fprintf (stderr,
                                         "%s: Unable to find user \"%s\".\n",
                                         program, config->user);
                                exit (EX_NOUSER);
                        }

                        uid = thisuser->pw_uid;
                }

                if (setuid (uid) < 0) {
                        fprintf (stderr,
                                 "%s: Unable to change to user \"%s\".\n",
                                 program, config->user);
                        exit (EX_NOPERM);
                }

                log_message (LOG_INFO, "Now running as user \"%s\".",
                             config->user);
        }
}

/**
 * convenience wrapper around reload_config_file
 * that also re-initializes logging.
 */
int reload_config (int reload_logging)
{
        int ret, ret2;
        struct config_s *c_next = get_next_config();

        debugf("reload_config() entry, reload_logging=%d\n", reload_logging);

        log_message (LOG_NOTICE, "Reloading config file (%s)", config_file);

        if (reload_logging) shutdown_logging ();

#ifdef WITH_CASPER
        /* Use FD-based reload if in capsicum mode */
        if (config_file_fd >= 0) {
                debugf("Using FD-based config reload (capsicum mode)\n");
                ret = reload_config_file_from_fd (config_file_fd, c_next);
        } else
#endif
        {
                debugf("Using file-based config reload\n");
                ret = reload_config_file (config_file, c_next);
        }

        debugf("reload_config_file returned %d\n", ret);

        if (ret == 0) {
#ifdef SSL_ENABLE
                debugf("SSL_ENABLE defined, checking SSL config\n");

                /* Initialize FDs to -1 if not set (reload_config_file may have zero-initialized them) */
                if (c_next->ssl_cert_fd == 0) c_next->ssl_cert_fd = -1;
                if (c_next->ssl_key_fd == 0) c_next->ssl_key_fd = -1;

                /* Copy SSL FDs from old config if available (capsicum mode) */
                if (config && config->ssl_cert_fd >= 0) {
                        debugf("Copying SSL FDs from old config\n");
                        c_next->ssl_cert_fd = config->ssl_cert_fd;
                        c_next->ssl_key_fd = config->ssl_key_fd;
                        /* Prevent old config from closing FDs */
                        config->ssl_cert_fd = -1;
                        config->ssl_key_fd = -1;
                }

                /* Create new SSL context if SSL is configured */
                debugf("c_next->ssl_port=%d\n", c_next->ssl_port);
                if (c_next->ssl_port > 0) {
                        debugf("SSL port configured, cert_file='%s', key_file='%s'\n",
                               c_next->ssl_cert_file ? c_next->ssl_cert_file : "(null)",
                               c_next->ssl_key_file ? c_next->ssl_key_file : "(null)");
                        if (!c_next->ssl_cert_file || !c_next->ssl_key_file) {
                                log_message(LOG_ERR,
                                           "SSLPort configured but certificate/key not specified");
                                fprintf(stderr, "ERROR: SSL cert/key not specified\n");
                                fflush(stderr);
                                ret = -1;
                        } else {
                                debugf("Creating SSL context\n");
                                /* Use FD-based context if FDs are available (capsicum mode) */
                                if (c_next->ssl_cert_fd >= 0 && c_next->ssl_key_fd >= 0) {
                                        debugf("Using FD-based SSL context (cert_fd=%d, key_fd=%d)\n",
                                               c_next->ssl_cert_fd, c_next->ssl_key_fd);
                                        c_next->ssl_ctx = ssl_context_create_from_fds(
                                                c_next->ssl_cert_fd,
                                                c_next->ssl_key_fd,
                                                c_next->ssl_cipher_suite);
                                } else {
                                        debugf("Using file-based SSL context (cert=%s, key=%s)\n",
                                               c_next->ssl_cert_file, c_next->ssl_key_file);
                                        c_next->ssl_ctx = ssl_context_create(
                                                c_next->ssl_cert_file,
                                                c_next->ssl_key_file,
                                                c_next->ssl_cipher_suite);
                                }
                                debugf("ssl_context_create returned %p\n", (void*)c_next->ssl_ctx);
                                if (!c_next->ssl_ctx) {
                                        log_message(LOG_ERR,
                                                   "Failed to create SSL context");
                                        fprintf(stderr, "ERROR: Failed to create SSL context\n");
                                        fflush(stderr);
                                        ret = -1;
                                }
                        }
                }
#endif
                if (ret == 0) {
                        if(config) free_config (config);
                        config = c_next;
                }
        }

        ret2 = reload_logging ? setup_logging () : 0;

        if (ret != 0)
                log_message (LOG_WARNING, "Reloading config file failed!");
        else
                log_message (LOG_NOTICE, "Reloading config file finished");

        return ret ? ret : ret2;
}

static void setup_sig(int sig, signal_func *sigh,
                     const char* signame, const char* argv0) {
        if (set_signal_handler (sig, sigh) == SIG_ERR) {
                fprintf (stderr, "%s: Could not set the \"%s\" signal.\n",
                         argv0, signame);
                exit (EX_OSERR);
        }
}

int
main (int argc, char **argv)
{
        int opt, daemonized = TRUE;

        debugf("main() starting, argc=%d\n", argc);

        srand(time(NULL)); /* for hashmap seeds */

        /* Only allow u+rw bits. This may be required for some versions
         * of glibc so that mkstemp() doesn't make us vulnerable.
         */
        umask (0177);

        log_message (LOG_NOTICE, "Initializing " PACKAGE " ...");

        debugf("Before config_init()\n");
        if (config_init()) {
                fprintf(stderr, "ERROR: config_init() failed\n");
                exit (EX_SOFTWARE);
        }
        debugf("After config_init()\n");

#ifdef SSL_ENABLE
        /* Initialize SSL library */
        debugf("Before ssl_init()\n");
        if (ssl_init() < 0) {
                fprintf(stderr, "ERROR: SSL initialization failed\n");
                exit (EX_SOFTWARE);
        }
        debugf("After ssl_init()\n");
#endif

        config_file = SYSCONFDIR "/tinyproxy.conf";

        debugf("Before getopt loop\n");
        while ((opt = getopt (argc, argv, "c:vdDh")) != EOF) {
                switch (opt) {
                case 'v':
                        display_version ();
                        exit (EX_OK);

                case 'd':
                        daemonized = FALSE;
                        break;

                case 'D':
                        debug_enabled = TRUE;
                        break;

                case 'c':
                        config_file = optarg;
                        break;

                case 'h':
                        display_usage ();
                        exit (EX_OK);

                default:
                        display_usage ();
                        exit (EX_USAGE);
                }
        }

        debugf("After getopt loop, config_file=%s, daemonized=%d\n", config_file, daemonized);

        /* Initialize SSL FD fields to -1 BEFORE first reload_config */
#ifdef SSL_ENABLE
        debugf("Initializing SSL FDs to -1\n");
        configs[0].ssl_cert_fd = -1;
        configs[0].ssl_key_fd = -1;
        configs[1].ssl_cert_fd = -1;
        configs[1].ssl_key_fd = -1;
#endif

        debugf("Before reload_config(0)\n");
        if (reload_config(0)) {
                fprintf(stderr, "ERROR: reload_config(0) failed\n");
                fflush(stderr);
                exit (EX_SOFTWARE);
        }
        debugf("After reload_config(0)\n");

        debugf("About to check SSL_ENABLE and WITH_CASPER conditions\n");

#if defined(SSL_ENABLE) && defined(WITH_CASPER)
        /* Open certificate and key files before entering capsicum mode */
        debugf("SSL_ENABLE and WITH_CASPER defined, ssl_port=%d\n", config->ssl_port);
        if (config->ssl_port > 0) {
                debugf("ssl_cert_file='%s', ssl_key_file='%s'\n",
                       config->ssl_cert_file ? config->ssl_cert_file : "(null)",
                       config->ssl_key_file ? config->ssl_key_file : "(null)");
                if (!config->ssl_cert_file || !config->ssl_key_file) {
                        fprintf(stderr, "ERROR: SSLPort configured but SSLCertificate "
                                       "or SSLCertificateKey not specified\n");
                        fflush(stderr);
                        exit (EX_SOFTWARE);
                }
                debugf("Certificate and key files configured, proceeding to open\n");

                /* Open certificate file */
                debugf("Attempting to open SSL cert file: %s\n", config->ssl_cert_file);
                config->ssl_cert_fd = open(config->ssl_cert_file, O_RDONLY);
                if (config->ssl_cert_fd < 0) {
                        fprintf(stderr, "ERROR: Failed to open certificate file %s: %s\n",
                               config->ssl_cert_file, strerror(errno));
                        fflush(stderr);
                        exit (EX_SOFTWARE);
                }
                debugf("Successfully opened SSL cert file (FD %d)\n", config->ssl_cert_fd);

                /* Open private key file */
                debugf("Attempting to open SSL key file: %s\n", config->ssl_key_file);
                config->ssl_key_fd = open(config->ssl_key_file, O_RDONLY);
                if (config->ssl_key_fd < 0) {
                        fprintf(stderr, "ERROR: Failed to open private key file %s: %s\n",
                               config->ssl_key_file, strerror(errno));
                        fflush(stderr);
                        close(config->ssl_cert_fd);
                        exit (EX_SOFTWARE);
                }
                debugf("Successfully opened SSL key file (FD %d)\n", config->ssl_key_fd);

                log_message(LOG_INFO,
                           "Opened SSL certificate and key files (FD %d, %d) for capsicum",
                           config->ssl_cert_fd, config->ssl_key_fd);
        }
        debugf("Finished SSL/Casper section\n");
#endif

#ifdef SSL_ENABLE
        /* Pre-seed OpenSSL entropy before entering capsicum mode */
        RAND_poll();
#endif

#ifdef WITH_CASPER
        /* Open config file before entering capsicum mode */
        config_file_fd = open(config_file, O_RDONLY);
        if (config_file_fd < 0) {
                fprintf(stderr, "ERROR: Failed to open config file %s: %s\n",
                       config_file, strerror(errno));
                exit (EX_SOFTWARE);
        }
        log_message(LOG_INFO,
                   "Opened config file (FD %d) for capsicum mode",
                   config_file_fd);

#ifdef FILTER_ENABLE
        /* Open filter file before entering capsicum mode */
        if (config->filter) {
                filter_file_fd = open(config->filter, O_RDONLY);
                if (filter_file_fd < 0) {
                        fprintf(stderr, "ERROR: Failed to open filter file %s: %s\n",
                               config->filter, strerror(errno));
                        exit (EX_SOFTWARE);
                }
                log_message(LOG_INFO,
                           "Opened filter file (FD %d) for capsicum mode",
                           filter_file_fd);
        }
#endif

        cap_begin();
#endif /* ifdef WITH_CASPER */

        init_stats ();

        /* If ANONYMOUS is turned on, make sure that Content-Length is
         * in the list of allowed headers, since it is required in a
         * HTTP/1.0 request. Also add the Content-Type header since it
         * goes hand in hand with Content-Length. */
        if (is_anonymous_enabled (config)) {
                anonymous_insert (config, safestrdup("Content-Length"));
                anonymous_insert (config, safestrdup("Content-Type"));
        }

        if (daemonized == TRUE) {
                if (!config->syslog && config->logf_name == NULL)
                        fprintf(stderr, "WARNING: logging deactivated "
                                "(can't log to stdout when daemonized)\n");

                makedaemon ();
        }

        setup_sig(SIGPIPE, SIG_IGN, "SIGPIPE", argv[0]);

#ifdef FILTER_ENABLE
        if (config->filter) {
#if defined(WITH_CASPER) && defined(FILTER_ENABLE)
                /* Use FD-based init if in capsicum mode */
                if (filter_file_fd >= 0)
                        filter_init_from_fd (filter_file_fd);
                else
#endif
                        filter_init ();
        }
#endif /* FILTER_ENABLE */

        /* Start listening on the selected port. */
        if (child_listening_sockets(config->listen_addrs, config->port) < 0) {
                fprintf (stderr, "%s: Could not create listening sockets.\n",
                         argv[0]);
                exit (EX_OSERR);
        }

        /* Create pid file before we drop privileges */
        if (config->pidpath) {
                if (pidfile_create (config->pidpath) < 0) {
                        fprintf (stderr, "%s: Could not create PID file.\n",
                                 argv[0]);
                        exit (EX_OSERR);
                }
        }

        /* Switch to a different user if we're running as root */
        if (geteuid () == 0)
                change_user (argv[0]);
        else
                log_message (LOG_INFO,
                             "Not running as root, so not changing UID/GID.");

        /* Create log file after we drop privileges */
        if (setup_logging ()) {
                exit (EX_SOFTWARE);
        }

        /* These signals are only for the parent process. */
        log_message (LOG_INFO, "Setting the various signals.");

        setup_sig (SIGCHLD, takesig, "SIGCHLD", argv[0]);
        setup_sig (SIGTERM, takesig, "SIGTERM", argv[0]);
        setup_sig (SIGINT, takesig, "SIGINT", argv[0]);
        if (daemonized) setup_sig (SIGHUP, takesig, "SIGHUP", argv[0]);
        setup_sig (SIGUSR1, takesig, "SIGUSR1", argv[0]);

        loop_records_init();

        /* Start the main loop */
        log_message (LOG_INFO, "Starting main loop. Accepting connections.");

        child_main_loop ();

        log_message (LOG_NOTICE, "Shutting down.");

        child_kill_children (SIGTERM);
        child_close_sock ();
        child_free_children();

        loop_records_destroy();

        /* Remove the PID file */
        if (config->pidpath != NULL && unlink (config->pidpath) < 0) {
                log_message (LOG_WARNING,
                             "Could not remove PID file \"%s\": %s.",
                             config->pidpath, strerror (errno));
        }

#ifdef FILTER_ENABLE
        if (config->filter)
                filter_destroy ();
#endif /* FILTER_ENABLE */

        free_config (config);

        shutdown_logging ();

        return EXIT_SUCCESS;
}
