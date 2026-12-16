/*
  Copyright @ 1999 ImageMagick Studio LLC, a non-profit organization
  dedicated to making software imaging solutions freely available.

  You may not use this file except in compliance with the License.  You may
  obtain a copy of the License at

    https://imagemagick.org/license/

  Unless required by applicable law or agreed to in writing, software
  distributed under the License is distributed on an "AS IS" BASIS,
  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
  See the License for the specific language governing permissions and
  limitations under the License.
*/
#ifndef MAGICK_BYTE_BUFFER_PRIVATE_H
#define MAGICK_BYTE_BUFFER_PRIVATE_H

#include <string.h>
#include "MagickCore/blob.h"
#include "MagickCore/blob-private.h"
#include "MagickCore/string_.h"

/*
  Only sizeof(data)-1 bytes are ever filled so that data[count] is always
  available for a terminating NUL.  The buffer must be zero-initialized
  (offset=0, count=0) by the caller before first use.
*/
typedef struct _MagickByteBuffer
{
  Image
    *image;

  ssize_t
    offset,
    count;

  unsigned char
    data[MagickMinBufferExtent];
} MagickByteBuffer;

static inline int PeekMagickByteBuffer(MagickByteBuffer *buffer)
{
  if ((buffer->offset >= buffer->count) && (buffer->offset > 0))
    {
      /*
        Buffer consumed: a short read means the blob is exhausted.
      */
      if (buffer->count != (ssize_t) sizeof(buffer->data)-1)
        return(EOF);
      buffer->offset=0;
      buffer->count=0;
    }
  if ((buffer->offset == 0) && (buffer->count == 0))
    {
      ssize_t
        count;

      count=ReadBlob(buffer->image,sizeof(buffer->data)-1,buffer->data);
      if (count < 1)
        {
          buffer->count=0;  /* never leave a negative count behind */
          return(EOF);
        }
      buffer->count=count;
      buffer->data[buffer->count]='\0';
    }
  if ((buffer->offset < 0) || (buffer->offset >= buffer->count))
    return(EOF);
  return((int) buffer->data[buffer->offset]);
}

static inline int ReadMagickByteBuffer(MagickByteBuffer *buffer)
{
  int
    result;

  result=PeekMagickByteBuffer(buffer);
  if (result != EOF)
    buffer->offset++;
  return(result);
}

static inline char *GetMagickByteBufferDatum(MagickByteBuffer *buffer)
{
  ssize_t
    count,
    i;

  /*
    Compact unread bytes to the front and top the buffer up.  A fresh buffer
    (nothing read yet) is filled as well.
  */
  if ((buffer->offset != 0) || (buffer->count == 0))
    {
      i=0;
      if ((buffer->offset > 0) && (buffer->offset < buffer->count))
        {
          i=buffer->count-buffer->offset;
          (void) memmove(buffer->data,buffer->data+buffer->offset,(size_t) i);
        }
      count=ReadBlob(buffer->image,(size_t) ((ssize_t) sizeof(buffer->data)-1-
        i),buffer->data+i);
      buffer->count=i;
      if (count > 0)
        buffer->count+=count;
      buffer->offset=0;
      buffer->data[buffer->count]='\0';
    }
  return((char *) buffer->data);
}

static inline void CheckMagickByteBuffer(MagickByteBuffer *buffer,
  const size_t length)
{
  if ((buffer->offset+(ssize_t) length) > buffer->count)
    (void) GetMagickByteBufferDatum(buffer);
}

static inline MagickBooleanType CompareMagickByteBuffer(MagickByteBuffer *buffer,
  const char *p,const size_t length)
{
  const char
    *q;

  if (length > (sizeof(buffer->data)-1))
    return(MagickFalse);
  CheckMagickByteBuffer(buffer,length);
  if ((buffer->offset+(ssize_t) length) > buffer->count)
    return(MagickFalse);  /* not enough valid data; don't compare stale bytes */
  q=(const char *) buffer->data+buffer->offset;
  if (LocaleNCompare(p,q,length) != 0)
    return(MagickFalse);
  return(MagickTrue);
}

static inline void SkipMagickByteBuffer(MagickByteBuffer *buffer,
  const size_t length)
{
  if (length > (sizeof(buffer->data)-1))
    return;
  CheckMagickByteBuffer(buffer,length);
  if ((buffer->offset+(ssize_t) length) <= buffer->count)
    buffer->offset+=(ssize_t) length;
}

static inline MagickBooleanType SkipMagickByteBufferUntilNewline(
  MagickByteBuffer *buffer)
{
  int
    c;

  for ( ; ; )
  {
    c=ReadMagickByteBuffer(buffer);
    if (c == EOF)
      return(MagickFalse);
    if ((c == '\n') || (c == '\r'))
      return(MagickTrue);
  }
}

#endif
