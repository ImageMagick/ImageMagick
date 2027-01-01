#!/usr/bin/perl
#
# An example of applying many settings in preparation for image creation.
#
#
use strict;
use warnings;
use Image::Magick;

my $im = Image::Magick->new;
my $e = $im->Set(
        font => 'Generic.ttf',
        background => 'none',
        fill => 'white',
        stroke => 'black',
        strokewidth => 2,
        gravity => 'East',
        pointsize => 48,
        size => '200x300',
);
die "$e" if "$e";

$e = $im->Read("caption:Lorem ipsum etc etc");
die "$e" if "$e";

$e = $im->Trim();
die "$e" if "$e";

$e = $im->Write('settings.pam');
die "$e" if "$e";
