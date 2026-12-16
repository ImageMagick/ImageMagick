// This may look like C code, but it is really -*- C++ -*-
//
// Copyright 1999 ImageMagick Studio LLC, a non-profit organization
// dedicated to making software imaging solutions freely available.
//
// Test Magick::Image::guidedFilter, guidedFilterChannel, and the STL
// guidedFilterImage function object.
//

#include <Magick++.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <list>
#include <string>

using namespace std;

using namespace Magick;

// Deterministic noise in [-0.5,0.5).
static unsigned int seed = 1U;
static double noise( void )
{
  seed = 1103515245U * seed + 12345U;
  return static_cast<double>( ( seed >> 8 ) & 0xffffff ) / 16777216.0 - 0.5;
}

// Build an image from a function returning normalized RGB values.
static Image synthesize( const size_t columns_, const size_t rows_,
                         double ( *function_ )( ssize_t, ssize_t, int ) )
{
  Image image( Geometry( columns_, rows_ ), Color( "black" ) );
  image.type( TrueColorType );
  image.modifyImage();
  Quantum *q = image.getPixels( 0, 0, columns_, rows_ );
  const size_t channels = image.channels();
  for ( ssize_t y = 0; y < static_cast<ssize_t>( rows_ ); y++ )
    for ( ssize_t x = 0; x < static_cast<ssize_t>( columns_ ); x++ )
      {
        for ( int c = 0; c < 3; c++ )
          {
            double value = QuantumRange * function_( x, y, c );
            value = value < 0.0 ? 0.0 : ( value > QuantumRange ?
              QuantumRange : value );
            q[c] = static_cast<Quantum>( value );
          }
        q += channels;
      }
  image.syncPixels();
  return image;
}

static double value( const Image &image_, const ssize_t x_, const ssize_t y_,
                     const int channel_ )
{
  const Quantum *p = image_.getConstPixels( x_, y_, 1, 1 );
  return QuantumScale * static_cast<double>( p[channel_] );
}

static bool channelsEqual( const Image &a_, const Image &b_,
                           const int channel_ )
{
  if ( a_.columns() != b_.columns() || a_.rows() != b_.rows() )
    return false;
  for ( ssize_t y = 0; y < static_cast<ssize_t>( a_.rows() ); y++ )
    for ( ssize_t x = 0; x < static_cast<ssize_t>( a_.columns() ); x++ )
      {
        const Quantum pixel = a_.getConstPixels( x, y, 1, 1 )[channel_];
        if ( pixel != b_.getConstPixels( x, y, 1, 1 )[channel_] )
          return false;
      }
  return true;
}

static double maxDifference( const Image &a_, const Image &b_,
                             const int channel_ )
{
  double maximum = 0.0;
  for ( ssize_t y = 0; y < static_cast<ssize_t>( a_.rows() ); y++ )
    for ( ssize_t x = 0; x < static_cast<ssize_t>( a_.columns() ); x++ )
      maximum = max( maximum, fabs( value( a_, x, y, channel_ ) -
        value( b_, x, y, channel_ ) ) );
  return maximum;
}

static double deviation( const Image &image_, const int channel_ )
{
  double count = 0.0, sum = 0.0, squares = 0.0;
  for ( ssize_t y = 0; y < static_cast<ssize_t>( image_.rows() ); y++ )
    for ( ssize_t x = 0; x < static_cast<ssize_t>( image_.columns() ); x++ )
      {
        const double v = value( image_, x, y, channel_ );
        sum += v;
        squares += v * v;
        count++;
      }
  sum /= count;
  return sqrt( fabs( squares / count - sum * sum ) );
}

static double textured( ssize_t x_, ssize_t y_, int c_ )
{
  return 0.5 + 0.3 * sin( 0.21 * x_ + 0.7 * c_ ) * cos( 0.13 * y_ ) +
    0.15 * noise();
}

static double noisyFlat( ssize_t, ssize_t, int )
{
  return 0.5 + 0.2 * noise();
}

static double step( ssize_t x_, ssize_t, int )
{
  return x_ < 32 ? 0.2 : 0.8;
}

int main( int /*argc*/, char **argv )
{
  // Initialize ImageMagick install location for Windows
  MagickPlusPlusGenesis genesis( *argv );

  int failures = 0;

  try
    {
      // Near identity with small, nonzero epsilon.
      seed = 1U;
      Image original = synthesize( 64, 48, textured );
      Image filtered = original;
      filtered.guidedFilter( 4.0, 1.0e-12 );
      if ( maxDifference( original, filtered, 0 ) > 1.0e-10 + 2.0 * QuantumScale )
        {
          cout << "Line: " << __LINE__ << "  identity failed" << endl;
          ++failures;
        }

      // Smoothing of a noisy flat region, exact and subsampled.
      seed = 7U;
      Image noisy = synthesize( 64, 64, noisyFlat );
      Image smooth = noisy;
      smooth.guidedFilter( 4.0, 0.1 );
      Image fast = noisy;
      fast.guidedFilter( 4.0, 0.1, 2 );
      if ( ( deviation( smooth, 0 ) > 0.25 * deviation( noisy, 0 ) ) ||
           ( deviation( fast, 0 ) > 0.25 * deviation( noisy, 0 ) ) )
        {
          cout << "Line: " << __LINE__ << "  smoothing failed" << endl;
          ++failures;
        }

      // A separate guide image keeps its edge in the output.
      Image guide = synthesize( 64, 64, step );
      Image guided = synthesize( 64, 64, step );
      guided.guidedFilter( guide, 6.0, 0.01 );
      if ( value( guided, 33, 10, 0 ) - value( guided, 30, 10, 0 ) < 0.55 )
        {
          cout << "Line: " << __LINE__ << "  guided edge lost" << endl;
          ++failures;
        }

      // Channel variant changes only the selected channel.
      Image channel = original;
      channel.guidedFilterChannel( RedChannel, 4.0, 0.05 );
      if ( ( !channelsEqual( original, channel, 1 ) ) ||
           ( !channelsEqual( original, channel, 2 ) ) ||
           ( maxDifference( original, channel, 0 ) < 0.01 ) )
        {
          cout << "Line: " << __LINE__ << "  channel variant failed" << endl;
          ++failures;
        }

      // Color guidance mode through the image artifact.
      Image color = original;
      color.artifact( "guided-filter:mode", "color" );
      color.guidedFilter( original, 3.0, 1.0e-12 );
      if ( maxDifference( original, color, 1 ) > 0.02 )
        {
          cout << "Line: " << __LINE__ << "  color mode failed" << endl;
          ++failures;
        }

      // STL function object, with and without a guide.
      list<Image> images;
      images.push_back( noisy );
      images.push_back( noisy );
      for_each( images.begin(), images.end(), guidedFilterImage( 4.0, 0.1 ) );
      for_each( images.begin(), images.end(),
        guidedFilterImage( noisy, 2.0, 0.1, 2 ) );
      if ( deviation( images.front(), 0 ) > 0.25 * deviation( noisy, 0 ) )
        {
          cout << "Line: " << __LINE__ << "  STL guidedFilterImage failed"
               << endl;
          ++failures;
        }

      // A guide of the wrong size throws.
      bool thrown = false;
      try
        {
          Image wrong = original;
          wrong.guidedFilter( Image( Geometry( 5, 5 ), Color( "white" ) ),
            2.0 );
        }
      catch ( Exception & )
        {
          thrown = true;
        }
      if ( !thrown )
        {
          cout << "Line: " << __LINE__ << "  size mismatch did not throw"
               << endl;
          ++failures;
        }
    }
  catch ( Exception &error_ )
    {
      cout << "Caught exception: " << error_.what() << endl;
      return 1;
    }
  catch ( exception &error_ )
    {
      cout << "Caught exception: " << error_.what() << endl;
      return 1;
    }

  if ( failures )
    {
      cout << failures << " failures" << endl;
      return 1;
    }

  return 0;
}
