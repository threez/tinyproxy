#!/usr/bin/env perl
use warnings;
use strict;
use IO::Socket::SSL;
use Socket qw(AF_INET);

$IO::Socket::SSL::DEBUG = 3;

print "Attempting SSL connection to 127.0.0.1:32124...\n";

my $socket = IO::Socket::SSL->new(
    PeerHost => '127.0.0.1',
    PeerPort => 32124,
    Proto => 'tcp',
    Family => AF_INET,
    SSL_verify_mode => 0x00,
) or die "Failed: $!, " . IO::Socket::SSL::errstr();

print "Success!\n";
print $socket "GET / HTTP/1.0\r\n\r\n";

while (<$socket>) {
    print;
}

close $socket;
