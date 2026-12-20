/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%    DDDD    IIIII   SSSSS  TTTTT  RRRR   IIIII  BBBB   U   U  TTTTT  EEEEE   %
%    D   D     I     SS       T    R   R    I    B   B  U   U    T    E       %
%    D   D     I      SSS     T    RRRR     I    BBBB   U   U    T    EEE     %
%    D   D     I        SS    T    R R      I    B   B  U   U    T    E       %
%    DDDD    IIIII   SSSSS    T    R  R   IIIII  BBBB    UUU     T    EEEEE   %
%                                                                             %
%                      CCCC   AAA    CCCC  H   H  EEEEE                       %
%                     C      A   A  C      H   H  E                           %
%                     C      AAAAA  C      HHHHH  EEE                         %
%                     C      A   A  C      H   H  E                           %
%                      CCCC  A   A   CCCC  H   H  EEEEE                       %
%                                                                             %
%                                                                             %
%                 MagickCore Distributed Pixel Cache Methods                  %
%                                                                             %
%                              Software Design                                %
%                                   Cristy                                    %
%                                January 2013                                 %
%                                                                             %
%                                                                             %
%  Copyright @ 1999 ImageMagick Studio LLC, a non-profit organization         %
%  dedicated to making software imaging solutions freely available.           %
%                                                                             %
%  You may not use this file except in compliance with the License.  You may  %
%  obtain a copy of the License at                                            %
%                                                                             %
%    https://imagemagick.org/license/                                         %
%                                                                             %
%  Unless required by applicable law or agreed to in writing, software        %
%  distributed under the License is distributed on an "AS IS" BASIS,          %
%  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.   %
%  See the License for the specific language governing permissions and        %
%  limitations under the License.                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
% A distributed pixel cache is an extension of the traditional pixel cache
% available on a single host.  The distributed pixel cache may span multiple
% servers so that it can grow in size and transactional capacity to support
% very large images.  Start up the pixel cache server on one or more machines.
% When you read or operate on an image and the local pixel cache resources are
% exhausted, ImageMagick contacts one or more of these remote pixel servers to
% store or retrieve pixels.
%
*/

/*
  Include declarations.
*/
#include "MagickCore/studio.h"
#include "MagickCore/cache.h"
#include "MagickCore/cache-private.h"
#include "MagickCore/distribute-cache.h"
#include "MagickCore/distribute-cache-private.h"
#include "MagickCore/exception.h"
#include "MagickCore/exception-private.h"
#include "MagickCore/geometry.h"
#include "MagickCore/image.h"
#include "MagickCore/image-private.h"
#include "MagickCore/list.h"
#include "MagickCore/locale_.h"
#include "MagickCore/memory_.h"
#include "MagickCore/nt-base-private.h"
#include "MagickCore/pixel.h"
#include "MagickCore/policy.h"
#include "MagickCore/random_.h"
#include "MagickCore/registry.h"
#include "MagickCore/splay-tree.h"
#include "MagickCore/string_.h"
#include "MagickCore/string-private.h"
#include "MagickCore/utility.h"
#include "MagickCore/utility-private.h"
#include "MagickCore/version.h"
#include "MagickCore/version-private.h"
#define SOCKET_TYPE int
#undef MAGICKCORE_HAVE_DISTRIBUTE_CACHE
#if defined(MAGICKCORE_DPC_SUPPORT)
#if defined(MAGICKCORE_HAVE_SOCKET) && defined(MAGICKCORE_THREAD_SUPPORT)
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <arpa/inet.h>
#define CLOSE_SOCKET(socket) (void) close_utf8(socket)
#define HANDLER_RETURN_TYPE void *
#define HANDLER_RETURN_VALUE (void *) NULL
#define SOCKET_TYPE int
#define LENGTH_TYPE size_t
#define MAGICKCORE_HAVE_DISTRIBUTE_CACHE 1
#elif defined(_MSC_VER)
#define CLOSE_SOCKET(socket) (void) closesocket(socket)
#define HANDLER_RETURN_TYPE DWORD WINAPI
#define HANDLER_RETURN_VALUE 0
#define LENGTH_TYPE int
#define MAGICKCORE_HAVE_DISTRIBUTE_CACHE 1
#define MAGICKCORE_HAVE_WINSOCK2 1
#endif
#endif

/*
  Define declarations.
*/
#define DPCAcceptBackoff  100  /* milliseconds */
#define DPCAttributesExtent  64  /* image attributes less the channel map */
#define DPCAuthenticationTimeout  5.0  /* seconds */
#define DPCChannelMapExtent  16  /* one channel map entry */
#define DPCCommandExtent  41  /* command, region, and length */
#define DPCCommandRecord  'C'
#define DPCHostname  "127.0.0.1"
#define DPCKeyIterations  100000  /* PBKDF2 iterations */
#define DPCKeySalt  "ImageMagick distributed pixel cache"
#define DPCMacLength  32
#define DPCMaxAttributesExtent \
  (DPCAttributesExtent+DPCChannelMapExtent*MaxPixelChannels)
#define DPCMaxClientWorkers  128
#define DPCMaxUnauthenticatedClientWorkers  16
#define DPCNonceLength  32
#define DPCPayloadRecord  'P'
#define DPCPendingConnections  10
#define DPCPort  6668
#define DPCProtocolVersion  2
#if defined(MAGICKCORE_HDRI_SUPPORT)
#  define DPCQuantumFormat  1U  /* floating-point samples */
#else
#  define DPCQuantumFormat  0U  /* integer samples */
#endif
#define DPCRecordHeaderExtent  (1+8+8+DPCMacLength)
#define DPCScratchExtent  16384  /* bytes; send-side encrypt buffer */
#define DPCStatusExtent  4
#define DPCStatusRecord  'S'
#ifndef MSG_NOSIGNAL
#  define MSG_NOSIGNAL 0
#endif

/*
  Typedef declarations.
*/
typedef struct
{
  unsigned char
    command;

  RectangleInfo
    region;

  MagickSizeType
    length;
} DPCCommand;

typedef struct
{
  uint32_t
    state[8];

  uint64_t
    count;

  unsigned char
    buffer[64];
} SHA256Hash;

/*
  Static declarations.
*/
#ifdef MAGICKCORE_HAVE_WINSOCK2
static SemaphoreInfo
  *winsock_semaphore = (SemaphoreInfo *) NULL;

static WSADATA
  *wsaData = (WSADATA*) NULL;
#endif

#if defined(MAGICKCORE_HAVE_DISTRIBUTE_CACHE)
static const unsigned char
  DPCBanner[8] = { 'M', 'G', 'K', 'D', 'P', 'C', 0, DPCProtocolVersion };

static MagickBooleanType
  dpc_master_key_valid = MagickFalse;

static SemaphoreInfo
  *dpc_semaphore = (SemaphoreInfo *) NULL;

static size_t
  dpc_clients = 0,
  dpc_unauthenticated_clients = 0;

static unsigned char
  dpc_master_key[DPCMacLength];
#endif

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   C o m p u t e H M A C S H A 2 5 6 M a c                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ComputeHMACSHA256Mac() computes an HMAC-SHA-256 message authentication
%  code (RFC 2104), optionally truncated to mac_length bytes.
%
%  The format of the ComputeHMACSHA256Mac method is:
%
%      int ComputeHMACSHA256Mac(const void *key,size_t key_length,
%        const void *message,size_t message_length,unsigned char *mac,
%        size_t mac_length)
%
%  A description of each parameter follows:
%
%    o key: the HMAC key.
%
%    o key_length: HMAC key length in bytes.
%
%    o message: the message.
%
%    o message_length: the message length in bytes.
%
%    o mac: the mac is computed and returned in this buffer.
%
%    o mac_length: the mac length in bytes .  mac must be at least this length.
%
*/

static inline void WipeDPCKey(unsigned char *key,const size_t length)
{
  volatile unsigned char
    *p = key;

  size_t
    i;

  for (i=0; i < length; i++)
    p[i]=0;
}

static void InitializeSHA256Hash(SHA256Hash *sha256_hash)
{
  sha256_hash->count=0;
  sha256_hash->state[0]=0x6a09e667;
  sha256_hash->state[1]=0xbb67ae85;
  sha256_hash->state[2]=0x3c6ef372;
  sha256_hash->state[3]=0xa54ff53a;
  sha256_hash->state[4]=0x510e527f;
  sha256_hash->state[5]=0x9b05688c;
  sha256_hash->state[6]=0x1f83d9ab;
  sha256_hash->state[7]=0x5be0cd19;
}

static void TransformSHA256Hash(SHA256Hash *sha256_hash,const unsigned char data[])
{
#define EP0(x)  (ROTRIGHT(x,2) ^ ROTRIGHT(x,13) ^ ROTRIGHT(x,22))
#define EP1(x)  (ROTRIGHT(x,6) ^ ROTRIGHT(x,11) ^ ROTRIGHT(x,25))
#define CH(x,y,z)  (((x) & (y)) ^ (~(x) & (z)))
#define MAJ(x,y,z)  (((x) & (y)) ^ ((x) & (z)) ^ ((y) & (z)))
#define ROTRIGHT(a,b)  (((a) >> (b)) | ((a) << (32-(b))))
#define SIG0(x)  (ROTRIGHT(x,7) ^ ROTRIGHT(x,18) ^ ((x) >> 3))
#define SIG1(x)  (ROTRIGHT(x,17) ^ ROTRIGHT(x,19) ^ ((x) >> 10))

  static const uint32_t K[64] =
  {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
    0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
    0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
    0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
    0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
    0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
    0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
  };

  uint32_t
    a,
    b,
    c,
    d,
    e,
    f,
    g,
    h,
    i,
    j,
    m[64];

  j=0;
  for (i=0; i < 16; i++, j+=4)
    m[i]=((uint32_t) data[j] << 24) | ((uint32_t) data[j+1] << 16) |
      ((uint32_t) data[j+2] << 8) | ((uint32_t) data[j+3]);
  for ( ; i < 64; i++)
    m[i]=SIG1(m[i-2])+m[i-7]+SIG0(m[i-15])+m[i-16];
  a=sha256_hash->state[0];
  b=sha256_hash->state[1];
  c=sha256_hash->state[2];
  d=sha256_hash->state[3];
  e=sha256_hash->state[4];
  f=sha256_hash->state[5];
  g=sha256_hash->state[6];
  h=sha256_hash->state[7];
  for (i=0; i < 64; i++)
  {
    uint32_t
      alpha = h+EP1(e)+CH(e,f,g)+K[i]+m[i],
      beta = EP0(a)+MAJ(a,b,c);

    h=g;
    g=f;
    f=e;
    e=d+alpha;
    d=c;
    c=b;
    b=a;
    a=alpha+beta;
  }
  sha256_hash->state[0]+=a;
  sha256_hash->state[1]+=b;
  sha256_hash->state[2]+=c;
  sha256_hash->state[3]+=d;
  sha256_hash->state[4]+=e;
  sha256_hash->state[5]+=f;
  sha256_hash->state[6]+=g;
  sha256_hash->state[7]+=h;
}

static void UpdateSHA256Hash(SHA256Hash *sha256_hash,const unsigned char *data,
  const size_t data_length)
{
  size_t
    i,
    index = (size_t) ((sha256_hash->count/8) % 64);

  if (data_length == 0)
    return;
  sha256_hash->count+=(uint64_t) data_length*8;
  i=0;
  if (index != 0)
    {
      size_t
        fill = 64-index;

      /*
        Top up a partially filled block first.
      */
      if (data_length < fill)
        {
          (void) memcpy(sha256_hash->buffer+index,data,data_length);
          return;
        }
      (void) memcpy(sha256_hash->buffer+index,data,fill);
      TransformSHA256Hash(sha256_hash,sha256_hash->buffer);
      i=fill;
    }
  /*
    Whole blocks are transformed straight from the input.
  */
  for ( ; (i+64) <= data_length; i+=64)
    TransformSHA256Hash(sha256_hash,data+i);
  if (i < data_length)
    (void) memcpy(sha256_hash->buffer,data+i,data_length-i);
}

static void FinalizeSHA256Hash(SHA256Hash *sha256_hash,unsigned char hash[32])
{
  size_t
     i,
     index = (size_t) ((sha256_hash->count/8) % 64),
     pad_length = (index < 56) ? (56-index) : (120-index);

  uint64_t
    bit_count = sha256_hash->count;  /* message length before padding */

  unsigned char
    pad[64];

  pad[0]=0x80;
  (void) memset(pad+1,0,pad_length-1);
  UpdateSHA256Hash(sha256_hash,pad,pad_length);
  for (i=0; i < 8; i++)
    pad[i]=(unsigned char) (bit_count >> ((7-i)*8));
  UpdateSHA256Hash(sha256_hash, pad, 8);
  for (i=0; i < 32; i++)
    hash[i]=(unsigned char) (sha256_hash->state[i/4] >> ((3-(i % 4))*8));
}

static void ComputeSHA256Hash(const unsigned char *data,size_t length,
  unsigned char hash[32])
{
  SHA256Hash
    sha256_hash;

  /*
    Hash a buffer in one shot.
  */
  InitializeSHA256Hash(&sha256_hash);
  UpdateSHA256Hash(&sha256_hash,data,length);
  FinalizeSHA256Hash(&sha256_hash,hash);
}

static int ComputeHMACSHA256MacParts(const void *key,size_t key_length,const void *header,
  size_t header_length,const void *message,size_t message_length,unsigned char *mac,
  size_t mac_length)
{
  SHA256Hash
    sha256_hash;

  size_t
    i;

  unsigned char
    full_hash[32],
    inner_hash[32],
    inner_pad[64],
    k_prime[64]={0},
    outer_pad[64];

  /*
    MAC = HMAC-SHA-256(key, header || message).  The header is optional associated data
    (e.g. the command, region, and sequence number).
  */
  if ((mac == (unsigned char *) NULL)  || (mac_length == 0))
    return(-1);
  if (((key == (const void *) NULL) && (key_length != 0)) ||
      ((header == (const void *) NULL) && (header_length != 0)) ||
      ((message == (const void *) NULL) && (message_length != 0)))
    return(-1);
  /*
    If key is longer than 64 bytes, hash it down first.
  */
  if (key_length > 64)
    ComputeSHA256Hash((unsigned char *) key,key_length,k_prime);
  else
    (void) memcpy(k_prime,key,key_length);
  /*
    Prepare inner pad and outer pad masks.
  */
  for (i=0; i < 64; i++)
  {
    inner_pad[i]=k_prime[i] ^ 0x36;
    outer_pad[i]=k_prime[i] ^ 0x5c;
  }
  /*
    Inner hash: SHA256(inner pad || message)
  */
  InitializeSHA256Hash(&sha256_hash);
  UpdateSHA256Hash(&sha256_hash,inner_pad,64);
  UpdateSHA256Hash(&sha256_hash,(const unsigned char *) header,header_length);
  UpdateSHA256Hash(&sha256_hash,(const unsigned char *) message,message_length);
  FinalizeSHA256Hash(&sha256_hash,inner_hash);
  /*
    Outer hash: SHA256(outer pad || inner hash)
  */
  InitializeSHA256Hash(&sha256_hash);
  UpdateSHA256Hash(&sha256_hash,outer_pad,64);
  UpdateSHA256Hash(&sha256_hash,inner_hash,32);
  FinalizeSHA256Hash(&sha256_hash,full_hash);
  /*
    Truncate or copy to destination buffer based on requested mac length.
  */
  (void) memcpy(mac,full_hash,(mac_length < 32) ? mac_length : 32);
  WipeDPCKey(k_prime,sizeof(k_prime));
  WipeDPCKey(inner_pad,sizeof(inner_pad));
  WipeDPCKey(outer_pad,sizeof(outer_pad));
  WipeDPCKey(inner_hash,sizeof(inner_hash));
  WipeDPCKey(full_hash,sizeof(full_hash));
  WipeDPCKey((unsigned char *) &sha256_hash,sizeof(sha256_hash));
  return(0);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   A c q u i r e D i s t r i b u t e C a c h e I n f o                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  AcquireDistributeCacheInfo() allocates the DistributeCacheInfo structure.
%
%  The format of the AcquireDistributeCacheInfo method is:
%
%      DistributeCacheInfo *AcquireDistributeCacheInfo(ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o exception: return any errors or warnings in this structure.
%
*/

#if !defined(MAGICKCORE_HAVE_DISTRIBUTE_CACHE)
static inline MagickOffsetType dpc_receive(SOCKET_TYPE magick_unused(file),
  const MagickSizeType magick_unused(length),
  unsigned char *magick_restrict magick_unused(message))
{
  magick_unreferenced(file);
  magick_unreferenced(length);
  magick_unreferenced(message);
  return(-1);
}
#else
static void SetSocketNoDelay(SOCKET_TYPE file)
{
  int
    one = 1;

  /*
    Disable Nagle.
  */
  (void) setsockopt(file,IPPROTO_TCP,TCP_NODELAY,(const char *) &one,
    (socklen_t) sizeof(one));
}

static void SetSocketKeepAlive(SOCKET_TYPE file)
{
  int
    one = 1;

  /*
    Let the kernel reap peers that vanish without closing the connection.
  */
  (void) setsockopt(file,SOL_SOCKET,SO_KEEPALIVE,(const char *) &one,
    (socklen_t) sizeof(one));
}

static void SetSocketNoSigPipe(SOCKET_TYPE file)
{
  /*
    MSG_NOSIGNAL is not universal.  Where it is missing, a send() to a peer
    that has gone away raises SIGPIPE, which ends the whole process: ask the
    socket to report EPIPE instead.
  */
#if defined(SO_NOSIGPIPE)
  int
    one = 1;

  (void) setsockopt(file,SOL_SOCKET,SO_NOSIGPIPE,(const char *) &one,
    (socklen_t) sizeof(one));
#else
  (void) file;
  magick_unreferenced(file);
#endif
}

static void SetSocketReceiveTimeout(SOCKET_TYPE file,double seconds)
{
  /*
    Set a receive timeout.
  */
#if defined(MAGICKCORE_HAVE_WINSOCK2)
  {
    DWORD timeout = (DWORD) (seconds*1000.0);
    (void) setsockopt(file,SOL_SOCKET,SO_RCVTIMEO,
      (const char *) &timeout,sizeof(timeout));
  }
#else
  {
    struct timeval tv;
    tv.tv_sec=(int) seconds;
    tv.tv_usec=(int) ((seconds-(double) tv.tv_sec)*1000000.0);
    (void) setsockopt(file,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv));
  }
#endif
}

static inline MagickOffsetType dpc_receive(SOCKET_TYPE file,
  const MagickSizeType length,unsigned char *magick_restrict message)
{
  MagickOffsetType offset = 0;
  while (offset < (MagickOffsetType) length)
  {
    MagickSizeType chunk = MagickMin(length-offset,(MagickSizeType)
      MagickMaxBufferExtent);
    ssize_t count = recv(file,(char *) message+offset,(LENGTH_TYPE) chunk,0);
    if (count > 0)
      offset+=(MagickOffsetType) count;
    else
      if (count == 0)
        return(0);
      else
        {
#ifdef MAGICKCORE_HAVE_WINSOCK2
          /*
            An expired SO_RCVTIMEO is WSAETIMEDOUT on Winsock (EAGAIN on
            POSIX): treat both alike, or an idle peer is dropped on Windows.
          */
          int wsa_err = WSAGetLastError();
          if ((wsa_err == WSAEINTR) || (wsa_err == WSAEWOULDBLOCK) ||
              (wsa_err == WSAETIMEDOUT))
            continue;
          if (wsa_err == WSAECONNRESET)
            return(-2);
#else
          if ((errno == EINTR) || (errno == EAGAIN) || (errno == EWOULDBLOCK))
            continue;
          if (errno == ECONNRESET)
            return(-2);
#endif
          return(-1);
        }
  }
  return(offset);
}

static inline MagickOffsetType dpc_receive_deadline(SOCKET_TYPE file,
  MagickSizeType length,unsigned char *message,double deadline)
{
  /*
    Enforce an absolute deadline for authentication and command reads.
  */
  MagickOffsetType offset = 0;
  while (offset < (MagickOffsetType) length)
  {
    double
      now = (double) time((time_t *) NULL),
      remaining = deadline-now;

    MagickSizeType
      chunk;

    ssize_t
      count;

    if (now >= deadline)
      return(-1);
    if (remaining < 0.001)
      remaining=0.001;
    SetSocketReceiveTimeout(file,remaining);
    chunk=MagickMin(length-offset,(MagickSizeType) MagickMaxBufferExtent);
    count=recv(file,(char *) message+offset,(LENGTH_TYPE) chunk,0);
    if (count > 0)
      offset+=(MagickOffsetType) count;
    else
      if (count == 0)
        return(0);
      else
        {
#ifdef MAGICKCORE_HAVE_WINSOCK2
          /*
            A timeout loops back to the deadline check above.
          */
          int wsa_err = WSAGetLastError();
          if ((wsa_err == WSAEINTR) || (wsa_err == WSAEWOULDBLOCK) ||
              (wsa_err == WSAETIMEDOUT))
            continue;
          if (wsa_err == WSAECONNRESET)
            return(-2);
          return(-1);
#else
          if ((errno == EINTR) || (errno == EAGAIN) || (errno == EWOULDBLOCK))
            continue;
          if (errno == ECONNRESET)
            return(-2);
          return(-1);
#endif
        }
  }
  return(offset);
}
#endif

#if defined(MAGICKCORE_HAVE_WINSOCK2)
static void InitializeWinsock2(MagickBooleanType use_lock)
{
  if (use_lock != MagickFalse)
    {
      if (winsock_semaphore == (SemaphoreInfo *) NULL)
        ActivateSemaphoreInfo(&winsock_semaphore);
      LockSemaphoreInfo(winsock_semaphore);
    }
  if (wsaData == (WSADATA *) NULL)
    {
      WSADATA
        *data;

      /*
        Publish wsaData only after a successful start-up: a failed
        allocation was dereferenced, and a failed start-up was later
        paired with WSACleanup().
      */
      data=(WSADATA *) AcquireMagickMemory(sizeof(*data));
      if ((data == (WSADATA *) NULL) ||
          (WSAStartup(MAKEWORD(2,2),data) != 0))
        {
          if (data != (WSADATA *) NULL)
            data=(WSADATA *) RelinquishMagickMemory(data);
          if (use_lock != MagickFalse)
            UnlockSemaphoreInfo(winsock_semaphore);
          ThrowFatalException(CacheFatalError,"WSAStartup failed");
        }
      wsaData=data;
    }
  if (use_lock != MagickFalse)
    UnlockSemaphoreInfo(winsock_semaphore);
}
#endif

#if !defined(MAGICKCORE_HAVE_DISTRIBUTE_CACHE)
static inline MagickOffsetType dpc_send(SOCKET_TYPE magick_unused(file),
  const MagickSizeType magick_unused(length),
  const void *magick_restrict magick_unused(message))
{
  magick_unreferenced(file);
  magick_unreferenced(length);
  magick_unreferenced(message);
  return(-1);
}
#else
static inline MagickOffsetType dpc_send(SOCKET_TYPE file,
  const MagickSizeType length,const void *magick_restrict message)
{
  MagickOffsetType
    i;

  ssize_t
    count;

  /*
    Ensure a complete message is sent.
  */
  count=0;
  for (i=0; i < (MagickOffsetType) length; i+=count)
  {
    count=(ssize_t) send(file,(const char *) message+i,(LENGTH_TYPE) MagickMin(
      length-(MagickSizeType) i,(MagickSizeType) MagickMaxBufferExtent),
      MSG_NOSIGNAL);
    if (count > 0)
      continue;
    /*
      Retry only a genuine interrupted call; a zero-byte send or any other
      error ends the transfer (errno is not consulted unless send failed).
    */
    if (count < 0)
      {
#if defined(MAGICKCORE_HAVE_WINSOCK2)
        if (WSAGetLastError() == WSAEINTR)
#else
        if (errno == EINTR)
#endif
          {
            count=0;
            continue;
          }
      }
    break;
  }
  return(i);
}
#endif

static void DPCKeystream(const unsigned char *stream_key,const unsigned char *mac,
  const MagickSizeType offset,unsigned char *data,const size_t length)
{
  SHA256Hash
    block_hash,
    keyed_hash;

  size_t
    i,
    k;

  uint64_t
    block;

  unsigned char
    counter[8],
    keystream[32];

  /*
    XOR data with keystream block n = SHA-256(stream key || mac || n).
  */
  InitializeSHA256Hash(&keyed_hash);
  UpdateSHA256Hash(&keyed_hash,stream_key,DPCMacLength);
  UpdateSHA256Hash(&keyed_hash,mac,DPCMacLength);
  (void) memset(keystream,0,sizeof(keystream));
  for (i=0; i < length; i++)
  {
    size_t
      j = (size_t) ((offset+i) & 31);

    if ((i == 0) || (j == 0))
      {
        block=(uint64_t) ((offset+i) >> 5);
        for (k=0; k < sizeof(counter); k++)
          counter[k]=(unsigned char) (block >> (8*k));
        block_hash=keyed_hash;
        UpdateSHA256Hash(&block_hash,counter,sizeof(counter));
        FinalizeSHA256Hash(&block_hash,keystream);
      }
    data[i]^=keystream[j];
  }
  WipeDPCKey(keystream,sizeof(keystream));
  WipeDPCKey((unsigned char *) &block_hash,sizeof(block_hash));
  WipeDPCKey((unsigned char *) &keyed_hash,sizeof(keyed_hash));
}

static inline int mac_compare(const unsigned char *a,const unsigned char *b,const size_t length)
{
  size_t
    i;

  volatile unsigned char
    difference = 0;

  /*
    Compare in time independent of where (or whether) the buffers differ.
  */
  for (i=0; i < length; i++)
    difference|=(unsigned char) (a[i] ^ b[i]);
  return(difference == 0 ? 0 : -1);
}

static inline unsigned char *PushDPCLong(unsigned char *p,const uint32_t value)
{
  p[0]=(unsigned char) value;
  p[1]=(unsigned char) (value >> 8);
  p[2]=(unsigned char) (value >> 16);
  p[3]=(unsigned char) (value >> 24);
  return(p+4);
}

static inline unsigned char *PushDPCLongLong(unsigned char *p,
  const uint64_t value)
{
  p=PushDPCLong(p,(uint32_t) (value & 0xffffffffU));
  return(PushDPCLong(p,(uint32_t) (value >> 32)));
}

static inline const unsigned char *PopDPCLong(const unsigned char *p,
  uint32_t *value)
{
  *value=((uint32_t) p[0]) | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) |
    ((uint32_t) p[3] << 24);
  return(p+4);
}

static inline MagickBooleanType IsDPCHostLSB(void)
{
  const uint16_t
    probe = 1;

  return(*((const unsigned char *) &probe) == 1 ? MagickTrue : MagickFalse);
}

static void SwapDPCSamples(unsigned char *samples,const size_t length,
  const size_t quantum)
{
  size_t
    i,
    j;

  /*
    Reverse the bytes of each sample: host order to wire order, or back.
  */
  for (i=0; (i+quantum) <= length; i+=quantum)
    for (j=0; j < (quantum/2); j++)
    {
      unsigned char
        byte = samples[i+j];

      samples[i+j]=samples[i+quantum-j-1];
      samples[i+quantum-j-1]=byte;
    }
}

static void FormatDPCRecordHeader(const unsigned char type,
  const uint64_t sequence,const MagickSizeType length,
  const unsigned char *context,unsigned char *header)
{
  unsigned char
    *p = header;

  /*
    Associated data bound into the MAC of every record:

      type || sequence || length || context

    The sequence number counts the records sent in one direction, so a
    record cannot be replayed, dropped, or reordered, and the MAC (which
    doubles as the keystream IV) is unique for every record.  The context of
    a payload or status record is the MAC of the command it belongs to, so a
    reply cannot be passed off as the answer to a different request.
  */
  *p++=type;
  p=PushDPCLongLong(p,sequence);
  p=PushDPCLongLong(p,(uint64_t) length);
  if (context != (const unsigned char *) NULL)
    (void) memcpy(p,context,DPCMacLength);
  else
    (void) memset(p,0,DPCMacLength);
}

static MagickBooleanType SendDPCRecord(DistributeCacheInfo *channel,
  const unsigned char type,const unsigned char *context,const void *data,
  const MagickSizeType length,const size_t quantum,unsigned char *record_mac)
{
  const unsigned char
    *p = (const unsigned char *) data;

  MagickBooleanType
    status;

  MagickSizeType
    offset;

  size_t
    extent,
    used;

  unsigned char
    *canonical,
    header[DPCRecordHeaderExtent],
    mac[DPCMacLength],
    scratch[DPCScratchExtent];

  /*
    Send MAC || (plaintext XOR keystream).  A quantum greater than one says
    the data are samples of that many bytes each: they travel least
    significant byte first.
  */
  (void) memset(mac,0,sizeof(mac));
  if (record_mac != (unsigned char *) NULL)
    (void) memset(record_mac,0,DPCMacLength);
  if (length > (MagickSizeType) MAGICK_SSIZE_MAX)
    return(MagickFalse);
  canonical=(unsigned char *) NULL;
  if ((quantum > 1) && (length != 0) && (IsDPCHostLSB() == MagickFalse))
    {
      canonical=(unsigned char *) AcquireMagickMemory((size_t) length);
      if (canonical == (unsigned char *) NULL)
        return(MagickFalse);
      (void) memcpy(canonical,p,(size_t) length);
      SwapDPCSamples(canonical,(size_t) length,quantum);
      p=canonical;
    }
  FormatDPCRecordHeader(type,channel->send_sequence++,length,context,header);
  status=MagickFalse;
  if (ComputeHMACSHA256MacParts(channel->send_mac_key,
        sizeof(channel->send_mac_key),header,sizeof(header),p,(size_t) length,
        mac,sizeof(mac)) == 0)
    {
      /*
        Encrypt into a scratch buffer: the caller's buffer may be the live
        cache.  The MAC rides along with the first chunk.
      */
      (void) memcpy(scratch,mac,sizeof(mac));
      extent=sizeof(mac);
      offset=0;
      used=0;
      for ( ; ; )
      {
        size_t
          chunk = (size_t) MagickMin(length-offset,(MagickSizeType)
            (sizeof(scratch)-extent));

        if (chunk != 0)
          {
            (void) memcpy(scratch+extent,p+offset,chunk);
            DPCKeystream(channel->send_stream_key,mac,offset,scratch+extent,
              chunk);
          }
        used=MagickMax(used,extent+chunk);
        if (dpc_send(channel->file,(MagickSizeType) (extent+chunk),scratch) !=
            (MagickOffsetType) (extent+chunk))
          break;
        offset+=(MagickSizeType) chunk;
        extent=0;
        if (offset == length)
          {
            status=MagickTrue;
            break;
          }
      }
      WipeDPCKey(scratch,used);  /* only what was written to it */
    }
  if (canonical != (unsigned char *) NULL)
    canonical=(unsigned char *) RelinquishMagickMemory(canonical);
  if (record_mac != (unsigned char *) NULL)
    (void) memcpy(record_mac,mac,sizeof(mac));
  return(status);
}

static MagickBooleanType OpenDPCRecord(DistributeCacheInfo *channel,
  const unsigned char type,const unsigned char *context,
  const unsigned char *record_mac,void *data,const MagickSizeType length,
  const size_t quantum)
{
  int
    status;

  unsigned char
    expected_mac[DPCMacLength],
    header[DPCRecordHeaderExtent];

  /*
    Decrypt a received record in place, then verify its MAC.  On failure the
    data is scrubbed: it is unauthenticated and may sit in the caller's live
    pixels.
  */
  if (length > (MagickSizeType) MAGICK_SSIZE_MAX)
    return(MagickFalse);
  FormatDPCRecordHeader(type,channel->receive_sequence++,length,context,
    header);
  DPCKeystream(channel->receive_stream_key,record_mac,0,(unsigned char *) data,
    (size_t) length);
  status=ComputeHMACSHA256MacParts(channel->receive_mac_key,
    sizeof(channel->receive_mac_key),header,sizeof(header),data,
    (size_t) length,expected_mac,sizeof(expected_mac));
  if (status == 0)
    status=mac_compare(record_mac,expected_mac,sizeof(expected_mac));
  WipeDPCKey(expected_mac,sizeof(expected_mac));
  if (status != 0)
    {
      if (length != 0)
        (void) memset(data,0,(size_t) length);
      return(MagickFalse);
    }
  if ((quantum > 1) && (IsDPCHostLSB() == MagickFalse))
    SwapDPCSamples((unsigned char *) data,(size_t) length,quantum);
  return(MagickTrue);
}

static MagickBooleanType ReceiveDPCRecord(DistributeCacheInfo *channel,
  const unsigned char type,const unsigned char *context,void *data,
  const MagickSizeType length,const size_t quantum)
{
  unsigned char
    record_mac[DPCMacLength];

  /*
    Receive MAC || ciphertext.
  */
  if (length > (MagickSizeType) MAGICK_SSIZE_MAX)
    return(MagickFalse);
  if (dpc_receive(channel->file,sizeof(record_mac),record_mac) !=
      (MagickOffsetType) sizeof(record_mac))
    return(MagickFalse);
  if (dpc_receive(channel->file,length,(unsigned char *) data) !=
      (MagickOffsetType) length)
    {
      if (length != 0)
        (void) memset(data,0,(size_t) length);  /* partial ciphertext */
      return(MagickFalse);
    }
  return(OpenDPCRecord(channel,type,context,record_mac,data,length,quantum));
}

static MagickBooleanType ReceiveDPCStatus(DistributeCacheInfo *channel,
  const unsigned char *context)
{
  uint32_t
    status;

  unsigned char
    message[DPCStatusExtent];

  /*
    The peer's verdict on the command whose MAC is the context.
  */
  if (ReceiveDPCRecord(channel,DPCStatusRecord,context,message,sizeof(message),
        0) == MagickFalse)
    return(MagickFalse);
  (void) PopDPCLong(message,&status);
  return(status == 1 ? MagickTrue : MagickFalse);
}

static MagickBooleanType SendDPCCommand(DistributeCacheInfo *channel,
  const unsigned char command,const RectangleInfo *region,
  const MagickSizeType length,unsigned char *context)
{
  unsigned char
    message[DPCCommandExtent],
    *p;

  /*
    command || width || height || x || y || length.  The MAC of the command
    record is returned as the context of the records that follow from it.
  */
  (void) memset(message,0,sizeof(message));
  p=message;
  *p++=command;
  if (region != (const RectangleInfo *) NULL)
    {
      p=PushDPCLongLong(p,(uint64_t) region->width);
      p=PushDPCLongLong(p,(uint64_t) region->height);
      p=PushDPCLongLong(p,(uint64_t) ((int64_t) region->x));
      p=PushDPCLongLong(p,(uint64_t) ((int64_t) region->y));
    }
  else
    p+=(ptrdiff_t) 32;
  p=PushDPCLongLong(p,(uint64_t) length);
  return(SendDPCRecord(channel,DPCCommandRecord,(const unsigned char *) NULL,
    message,sizeof(message),0,context));
}

#if !defined(MAGICKCORE_HAVE_DISTRIBUTE_CACHE)
static int ConnectPixelCacheServer(const char *magick_unused(hostname),
  const int magick_unused(port),DistributeCacheInfo *magick_unused(server_info),
  ExceptionInfo *exception)
{
  magick_unreferenced(hostname);
  magick_unreferenced(port);
  magick_unreferenced(server_info);
  (void) ThrowMagickException(exception,GetMagickModule(),MissingDelegateError,
    "DelegateLibrarySupportNotBuiltIn","distributed pixel cache");
  return(-1);
}
#else
static void LockDPCSemaphore(void)
{
  if (dpc_semaphore == (SemaphoreInfo *) NULL)
    ActivateSemaphoreInfo(&dpc_semaphore);
  LockSemaphoreInfo(dpc_semaphore);
}

static void DeriveDPCMasterKey(const char *shared_secret,
  unsigned char key[DPCMacLength])
{
  SHA256Hash
    inner_hash,
    inner_pad_hash,
    outer_hash,
    outer_pad_hash;

  size_t
    i,
    j,
    length;

  static const unsigned char
    block_index[4] = { 0, 0, 0, 1 };

  unsigned char
    block[64],
    k_prime[64] = { 0 },
    u[DPCMacLength];

  /*
    key = PBKDF2-HMAC-SHA-256(shared secret, salt, iterations), one block.
    The shared secret is a passphrase an administrator typed into a policy
    file.  Anyone who records a handshake can test guesses at it offline;
    the iteration count is what each guess costs them.  The HMAC pads are
    hashed once and reused by every iteration.
  */
  length=strlen(shared_secret);
  if (length > sizeof(k_prime))
    ComputeSHA256Hash((const unsigned char *) shared_secret,length,k_prime);
  else
    (void) memcpy(k_prime,shared_secret,length);
  for (i=0; i < sizeof(block); i++)
    block[i]=k_prime[i] ^ 0x36;
  InitializeSHA256Hash(&inner_pad_hash);
  UpdateSHA256Hash(&inner_pad_hash,block,sizeof(block));
  for (i=0; i < sizeof(block); i++)
    block[i]=k_prime[i] ^ 0x5c;
  InitializeSHA256Hash(&outer_pad_hash);
  UpdateSHA256Hash(&outer_pad_hash,block,sizeof(block));
  inner_hash=inner_pad_hash;
  UpdateSHA256Hash(&inner_hash,(const unsigned char *) DPCKeySalt,
    strlen(DPCKeySalt));
  UpdateSHA256Hash(&inner_hash,block_index,sizeof(block_index));
  FinalizeSHA256Hash(&inner_hash,u);
  outer_hash=outer_pad_hash;
  UpdateSHA256Hash(&outer_hash,u,sizeof(u));
  FinalizeSHA256Hash(&outer_hash,u);
  (void) memcpy(key,u,sizeof(u));
  for (i=1; i < DPCKeyIterations; i++)
  {
    inner_hash=inner_pad_hash;
    UpdateSHA256Hash(&inner_hash,u,sizeof(u));
    FinalizeSHA256Hash(&inner_hash,u);
    outer_hash=outer_pad_hash;
    UpdateSHA256Hash(&outer_hash,u,sizeof(u));
    FinalizeSHA256Hash(&outer_hash,u);
    for (j=0; j < sizeof(u); j++)
      key[j]^=u[j];
  }
  WipeDPCKey(block,sizeof(block));
  WipeDPCKey(k_prime,sizeof(k_prime));
  WipeDPCKey(u,sizeof(u));
  WipeDPCKey((unsigned char *) &inner_hash,sizeof(inner_hash));
  WipeDPCKey((unsigned char *) &inner_pad_hash,sizeof(inner_pad_hash));
  WipeDPCKey((unsigned char *) &outer_hash,sizeof(outer_hash));
  WipeDPCKey((unsigned char *) &outer_pad_hash,sizeof(outer_pad_hash));
}

static MagickBooleanType GetDPCMasterKey(unsigned char key[DPCMacLength])
{
  MagickBooleanType
    status;

  /*
    The master key is derived from the cache:shared-secret policy on first
    use and cached; the secret itself is not kept.
  */
  LockDPCSemaphore();
  if (dpc_master_key_valid == MagickFalse)
    {
      char
        *shared_secret;

      shared_secret=GetPolicyValue("cache:shared-secret");
      if (shared_secret != (char *) NULL)
        {
          DeriveDPCMasterKey(shared_secret,dpc_master_key);
          WipeDPCKey((unsigned char *) shared_secret,strlen(shared_secret));
          shared_secret=DestroyString(shared_secret);
          dpc_master_key_valid=MagickTrue;
        }
    }
  status=dpc_master_key_valid;
  if (status != MagickFalse)
    (void) memcpy(key,dpc_master_key,DPCMacLength);
  UnlockSemaphoreInfo(dpc_semaphore);
  return(status);
}

static void GetDPCNonce(unsigned char nonce[DPCNonceLength])
{
  RandomInfo
    *random_info;

  StringInfo
    *entropy;

  random_info=AcquireRandomInfo();
  entropy=GetRandomKey(random_info,DPCNonceLength);
  (void) memcpy(nonce,GetStringInfoDatum(entropy),DPCNonceLength);
  entropy=DestroyStringInfo(entropy);
  random_info=DestroyRandomInfo(random_info);
}

static int ComputeHMACSHA256Mac(const void *key,size_t key_length,const void *message,
  size_t message_length,unsigned char *mac,size_t mac_length)
{
  return(ComputeHMACSHA256MacParts(key,key_length,(const void *) NULL,0,message,message_length,
    mac,mac_length));
}

static inline int ExpandDPCKey(const unsigned char *session_secret,
  const char *label,unsigned char *key)
{
  return(ComputeHMACSHA256Mac(session_secret,DPCMacLength,label,strlen(label),
    key,DPCMacLength));
}


static inline const unsigned char *PopDPCLongLong(const unsigned char *p,
  uint64_t *value)
{
  uint32_t
    high,
    low;

  p=PopDPCLong(p,&low);
  p=PopDPCLong(p,&high);
  *value=((uint64_t) high << 32) | (uint64_t) low;
  return(p);
}

static MagickBooleanType DeriveDPCSessionKeys(const unsigned char *master_key,
  const unsigned char *transcript,const size_t transcript_extent,
  const MagickBooleanType server,DistributeCacheInfo *channel,
  unsigned char *client_proof,unsigned char *server_proof)
{
  int
    status;

  unsigned char
    client_mac_key[DPCMacLength],
    client_stream_key[DPCMacLength],
    server_mac_key[DPCMacLength],
    server_stream_key[DPCMacLength],
    session_id[DPCMacLength],
    session_secret[DPCMacLength];

  /*
    session secret = HMAC(master key, "session" || transcript)

    The transcript is banner || server nonce || client nonce.  Each peer
    contributes a nonce, so neither can be handed a recorded session, and
    everything below is unique to this connection.  The proofs show each
    peer the other holds the master key; the client and the server each
    send with their own MAC and stream keys.
  */
  status=ComputeHMACSHA256MacParts(master_key,DPCMacLength,"session",7,
    transcript,transcript_extent,session_secret,sizeof(session_secret));
  status|=ExpandDPCKey(session_secret,"client proof",client_proof);
  status|=ExpandDPCKey(session_secret,"server proof",server_proof);
  status|=ExpandDPCKey(session_secret,"client mac",client_mac_key);
  status|=ExpandDPCKey(session_secret,"client stream",client_stream_key);
  status|=ExpandDPCKey(session_secret,"server mac",server_mac_key);
  status|=ExpandDPCKey(session_secret,"server stream",server_stream_key);
  status|=ExpandDPCKey(session_secret,"session id",session_id);
  if (status == 0)
    {
      (void) memcpy(channel->send_mac_key,server != MagickFalse ?
        server_mac_key : client_mac_key,DPCMacLength);
      (void) memcpy(channel->send_stream_key,server != MagickFalse ?
        server_stream_key : client_stream_key,DPCMacLength);
      (void) memcpy(channel->receive_mac_key,server != MagickFalse ?
        client_mac_key : server_mac_key,DPCMacLength);
      (void) memcpy(channel->receive_stream_key,server != MagickFalse ?
        client_stream_key : server_stream_key,DPCMacLength);
      (void) PopDPCLongLong(session_id,&channel->session_key);
      channel->send_sequence=0;
      channel->receive_sequence=0;
    }
  WipeDPCKey(client_mac_key,sizeof(client_mac_key));
  WipeDPCKey(client_stream_key,sizeof(client_stream_key));
  WipeDPCKey(server_mac_key,sizeof(server_mac_key));
  WipeDPCKey(server_stream_key,sizeof(server_stream_key));
  WipeDPCKey(session_id,sizeof(session_id));
  WipeDPCKey(session_secret,sizeof(session_secret));
  return(status == 0 ? MagickTrue : MagickFalse);
}

static inline void WipeDPCSessionKeys(DistributeCacheInfo *channel)
{
  WipeDPCKey(channel->send_mac_key,sizeof(channel->send_mac_key));
  WipeDPCKey(channel->send_stream_key,sizeof(channel->send_stream_key));
  WipeDPCKey(channel->receive_mac_key,sizeof(channel->receive_mac_key));
  WipeDPCKey(channel->receive_stream_key,sizeof(channel->receive_stream_key));
}

static SOCKET_TYPE ConnectTCPSocket(const char *hostname,const int port,ExceptionInfo *exception)
{
  char
    *message,
    service[MagickPathExtent];

  int
    error,
    status;

  SOCKET_TYPE
    client_socket;

  struct addrinfo
    hints,
    *p,
    *result;

  (void) memset(&hints,0,sizeof(hints));
  hints.ai_family=AF_INET;
  hints.ai_socktype=SOCK_STREAM;
  (void) FormatLocaleString(service,MagickPathExtent,"%d",port);
  status=getaddrinfo(hostname,service,&hints,&result);
  if (status != 0)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),CacheError,"DistributedPixelCache",
        "'%s': %s",hostname,gai_strerror(status));
      return((SOCKET_TYPE) -1);
    }
  /*
    Try each resolved address until one accepts the connection.
  */
  client_socket=(SOCKET_TYPE) -1;
  error=0;
  for (p=result; p != (struct addrinfo *) NULL; p=p->ai_next)
  {
    client_socket=(SOCKET_TYPE) socket(p->ai_family,p->ai_socktype,p->ai_protocol);
    if (client_socket == -1)
      {
        error=errno;
        continue;
      }
    if (connect(client_socket,p->ai_addr,(socklen_t) p->ai_addrlen) == 0)
      break;
    error=errno;  /* capture before close() can overwrite it */
    CLOSE_SOCKET(client_socket);
    client_socket=(SOCKET_TYPE) -1;
  }
  freeaddrinfo(result);
  if (client_socket == -1)
    {
      message=GetExceptionMessage(error);
      (void) ThrowMagickException(exception,GetMagickModule(),CacheError,"DistributedPixelCache",
        "'%s': %s",hostname,message);
      message=DestroyString(message);
      return((SOCKET_TYPE) -1);
    }
  return(client_socket);
}

#if !defined(MAGICKCORE_HAVE_WINSOCK2)
static SOCKET_TYPE ConnectUnixSocket(const char *path,ExceptionInfo *exception)
{
  char
    *message;

  int
    error;

  SOCKET_TYPE
    client_socket;

  struct sockaddr_un
    address;

  /*
    Connect to a distributed pixel cache server on a Unix domain socket.
  */
  (void) memset(&address,0,sizeof(address));
  address.sun_family=AF_UNIX;
  if (strlen(path) >= sizeof(address.sun_path))
    {
      (void) ThrowMagickException(exception,GetMagickModule(),CacheError,
        "DistributedPixelCache","'%s': socket path too long",path);
      return((SOCKET_TYPE) -1);
    }
  (void) CopyMagickString(address.sun_path,path,sizeof(address.sun_path));
  client_socket=(SOCKET_TYPE) socket(AF_UNIX,SOCK_STREAM,0);
  if (client_socket == -1)
    {
      error=errno;
      message=GetExceptionMessage(error);
      (void) ThrowMagickException(exception,GetMagickModule(),CacheError,
        "DistributedPixelCache","'%s': %s",path,message);
      message=DestroyString(message);
      return((SOCKET_TYPE) -1);
    }
  if (connect(client_socket,(struct sockaddr *) &address,
      (socklen_t) sizeof(address)) != 0)
    {
      error=errno;  /* capture before close() can overwrite it */
      CLOSE_SOCKET(client_socket);
      message=GetExceptionMessage(error);
      (void) ThrowMagickException(exception,GetMagickModule(),CacheError,
        "DistributedPixelCache","'%s': %s",path,message);
      message=DestroyString(message);
      return((SOCKET_TYPE) -1);
    }
  return(client_socket);
}
#endif

static int ConnectPixelCacheServer(const char *hostname,const int port,
  DistributeCacheInfo *server_info,ExceptionInfo *exception)
{
  double
    deadline;

  MagickBooleanType
    status;

  SOCKET_TYPE
    client_socket;

  unsigned char
    client_proof[DPCMacLength],
    master_key[DPCMacLength],
    message[DPCNonceLength+DPCMacLength],
    server_proof[DPCMacLength],
    transcript[sizeof(DPCBanner)+2*DPCNonceLength];

  /*
    Connect to the distributed pixel cache server and authenticate it.  A
    port of 0 means that hostname is the path of a Unix domain socket.  The
    master key is derived before connecting: the first derivation takes a
    while, and the server allows only so long for the handshake.
  */
  if (GetDPCMasterKey(master_key) == MagickFalse)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),CacheError,
        "DistributedPixelCache","'%s': shared secret required",hostname);
      return(-1);
    }
#if defined(MAGICKCORE_HAVE_WINSOCK2)
  InitializeWinsock2(MagickTrue);
#endif
  if (port == 0)
    {
#if !defined(MAGICKCORE_HAVE_WINSOCK2)
      client_socket=ConnectUnixSocket(hostname,exception);
#else
      (void) ThrowMagickException(exception,GetMagickModule(),CacheError,
        "DistributedPixelCache","'%s': Unix domain sockets are not supported "
        "on this platform",hostname);
      client_socket=(SOCKET_TYPE) -1;
#endif
    }
  else
    {
      client_socket=ConnectTCPSocket(hostname,port,exception);
      if (client_socket != -1)
        {
          SetSocketNoDelay(client_socket);
          SetSocketKeepAlive(client_socket);
        }
    }
  if (client_socket == -1)
    {
      WipeDPCKey(master_key,sizeof(master_key));
      return(-1);
    }
  SetSocketNoSigPipe(client_socket);
  /*
    Receive the banner and the server nonce, without hanging on a silent
    server.
  */
  deadline=(double) time((time_t *) NULL)+DPCAuthenticationTimeout;
  if (dpc_receive_deadline(client_socket,sizeof(DPCBanner)+DPCNonceLength,
        transcript,deadline) !=
      (MagickOffsetType) (sizeof(DPCBanner)+DPCNonceLength))
    {
      CLOSE_SOCKET(client_socket);
      WipeDPCKey(master_key,sizeof(master_key));
      (void) ThrowMagickException(exception,GetMagickModule(),CacheError,
        "DistributedPixelCache","'%s': unable to receive server nonce",
        hostname);
      return(-1);
    }
  if (memcmp(transcript,DPCBanner,sizeof(DPCBanner)) != 0)
    {
      CLOSE_SOCKET(client_socket);
      WipeDPCKey(master_key,sizeof(master_key));
      (void) ThrowMagickException(exception,GetMagickModule(),CacheError,
        "DistributedPixelCache","'%s': incompatible protocol version",
        hostname);
      return(-1);
    }
  /*
    Send the client nonce and proof, then require the server's proof: the
    server must hold the shared secret too, and its proof covers our nonce,
    so it cannot be a recording.
  */
  GetDPCNonce(transcript+sizeof(DPCBanner)+DPCNonceLength);
  status=DeriveDPCSessionKeys(master_key,transcript,sizeof(transcript),
    MagickFalse,server_info,client_proof,server_proof);
  WipeDPCKey(master_key,sizeof(master_key));
  if (status != MagickFalse)
    {
      (void) memcpy(message,transcript+sizeof(DPCBanner)+DPCNonceLength,
        DPCNonceLength);
      (void) memcpy(message+DPCNonceLength,client_proof,DPCMacLength);
      if (dpc_send(client_socket,sizeof(message),message) !=
          (MagickOffsetType) sizeof(message))
        status=MagickFalse;
    }
  if (status != MagickFalse)
    {
      if ((dpc_receive_deadline(client_socket,DPCMacLength,message,deadline) !=
           (MagickOffsetType) DPCMacLength) ||
          (mac_compare(message,server_proof,DPCMacLength) != 0))
        status=MagickFalse;
    }
  WipeDPCKey(client_proof,sizeof(client_proof));
  WipeDPCKey(server_proof,sizeof(server_proof));
  if (status == MagickFalse)
    {
      CLOSE_SOCKET(client_socket);
      WipeDPCSessionKeys(server_info);
      (void) ThrowMagickException(exception,GetMagickModule(),CacheError,
        "DistributedPixelCache","'%s': authentication failed",hostname);
      return(-1);
    }
  SetSocketReceiveTimeout(client_socket,0.0);  /* back to blocking reads */
  return((int) client_socket);
}
#endif

static inline const char *GetDPCUnixPath(const char *host)
{
  /*
    A cache:hosts entry that names a Unix domain socket: path (/run/magick/dpc.sock) or a
    path with a "unix:" prefix (unix:dpc.sock).
  */
  if (host == (const char *) NULL)
    return((const char *) NULL);
  if (LocaleNCompare(host,"unix:",5) == 0)
    {
      host+=5;
      return(*host != '\0' ? host : (const char *) NULL);
    }
  if (*host == '/')
    return(host);
  return((const char *) NULL);
}

static char **RelinquishHostList(char **hostlist,const int argc)
{
  ssize_t
    i;

  for (i=0; i < (ssize_t) argc; i++)
    hostlist[i]=DestroyString(hostlist[i]);
  return((char **) RelinquishMagickMemory(hostlist));
}

static char *GetHostname(int *port,ExceptionInfo *exception)
{
  char
    *host,
    *hosts,
    **hostlist;

  int
    argc;

  static size_t
    id = 0;

  /*
    Parse host list (e.g. 192.168.100.1:6668,192.168.100.2:6668 or
    unix:/run/magick/dpc.sock).
  */
  *port=DPCPort;
  hosts=(char *) GetImageRegistry(StringRegistryType,"cache:hosts",exception);
  if (hosts == (char *) NULL)
    return(AcquireString(DPCHostname));
  (void) SubstituteString(&hosts,","," ");
  hostlist=StringToArgv(hosts,&argc);
  hosts=DestroyString(hosts);
  if (hostlist == (char **) NULL)
    return(AcquireString(DPCHostname));
  if ((argc-1) == 0)
    {
      hostlist=RelinquishHostList(hostlist,argc);
      return(AcquireString(DPCHostname));
    }
  {
    size_t host_count = (size_t) argc-1;
    size_t index = (id++ % host_count)+1;
    hosts=AcquireString(hostlist[index]);
  }
  hostlist=RelinquishHostList(hostlist,argc);
  {
    const char
      *unix_path;

    /*
      A Unix socket entry keeps its path as is: no host:port splitting.
    */
    unix_path=GetDPCUnixPath(hosts);
    if (unix_path != (const char *) NULL)
      {
        host=AcquireString(unix_path);
        hosts=DestroyString(hosts);
        *port=0;
        return(host);
      }
  }
  (void) SubstituteString(&hosts,":"," ");
  hostlist=StringToArgv(hosts,&argc);
  hosts=DestroyString(hosts);  /* was leaked on every call */
  if (hostlist == (char **) NULL)
    return(AcquireString(DPCHostname));
  if ((argc < 2) || (hostlist[1] == (char *) NULL))
    {
      hostlist=RelinquishHostList(hostlist,argc);
      return(AcquireString(DPCHostname));
    }
  host=AcquireString(hostlist[1]);
  if ((argc > 2) && (hostlist[2] != (char *) NULL))
    {
      long
        value;

      value=StringToLong(hostlist[2]);
      if ((value > 0) && (value <= 65535))
        *port=(int) value;
      else
        (void) ThrowMagickException(exception,GetMagickModule(),CacheWarning,
          "DistributedPixelCache","invalid port '%s', using %d",hostlist[2],
          DPCPort);
    }
  hostlist=RelinquishHostList(hostlist,argc);
  return(host);
}

MagickPrivate DistributeCacheInfo *AcquireDistributeCacheInfo(
  ExceptionInfo *exception)
{
  char
    *hostname;

  DistributeCacheInfo
    *server_info;

  /*
    Connect to the distributed pixel cache server.
  */
  server_info=(DistributeCacheInfo *) AcquireCriticalMemory(
    sizeof(*server_info));
  (void) memset(server_info,0,sizeof(*server_info));
  server_info->signature=MagickCoreSignature;
  server_info->port=0;
  hostname=GetHostname(&server_info->port,exception);
  server_info->file=ConnectPixelCacheServer(hostname,server_info->port,
    server_info,exception);
  if (server_info->file == -1)
    server_info=DestroyDistributeCacheInfo(server_info);
  else
    {
      (void) CopyMagickString(server_info->hostname,hostname,MagickPathExtent);
      server_info->debug=(GetLogEventMask() & CacheEvent) != 0 ? MagickTrue :
        MagickFalse;
    }
  hostname=DestroyString(hostname);
  return(server_info);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   D e s t r o y D i s t r i b u t e C a c h e I n f o                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  DestroyDistributeCacheInfo() deallocates memory associated with an
%  DistributeCacheInfo structure.
%
%  The format of the DestroyDistributeCacheInfo method is:
%
%      DistributeCacheInfo *DestroyDistributeCacheInfo(
%        DistributeCacheInfo *server_info)
%
%  A description of each parameter follows:
%
%    o server_info: the distributed cache info.
%
*/
MagickPrivate DistributeCacheInfo *DestroyDistributeCacheInfo(
  DistributeCacheInfo *server_info)
{
  assert(server_info != (DistributeCacheInfo *) NULL);
  assert(server_info->signature == MagickCoreSignature);
#if defined(MAGICKCORE_HAVE_DISTRIBUTE_CACHE)
  if (server_info->file >= 0)
    CLOSE_SOCKET(server_info->file);
#endif
  WipeDPCKey(server_info->send_mac_key,sizeof(server_info->send_mac_key));
  WipeDPCKey(server_info->send_stream_key,
    sizeof(server_info->send_stream_key));
  WipeDPCKey(server_info->receive_mac_key,
    sizeof(server_info->receive_mac_key));
  WipeDPCKey(server_info->receive_stream_key,
    sizeof(server_info->receive_stream_key));
  server_info->signature=(~MagickCoreSignature);
  server_info=(DistributeCacheInfo *) RelinquishMagickMemory(server_info);
  return(server_info);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   D i s t r i b u t e P i x e l C a c h e S e r v e r                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  DistributePixelCacheServer() waits on the specified port for commands to
%  create, read, update, or destroy a pixel cache.  If the cache:unix-socket
%  policy is set, the server instead listens on that Unix domain socket (the
%  port is ignored) and creates it accessible to its owner only.  Clients
%  select it with a cache:hosts entry of unix:/path or an absolute /path.
%
%  The format of the DistributePixelCacheServer() method is:
%
%      void DistributePixelCacheServer(const int port,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o port: connect the distributed pixel cache at this port.
%
%    o exception: return any errors or warnings in this structure.
%
*/

#if !defined(MAGICKCORE_HAVE_DISTRIBUTE_CACHE)
MagickExport void DistributePixelCacheServer(const int magick_unused(port),
  ExceptionInfo *magick_unused(exception))
{
  magick_unreferenced(port);
  magick_unreferenced(exception);
  ThrowFatalException(MissingDelegateError,"DelegateLibrarySupportNotBuiltIn");
}
#else
static MagickBooleanType ReceiveDPCRecordVerified(DistributeCacheInfo *channel,
  const unsigned char *context,void *data,const MagickSizeType length,
  const size_t quantum)
{
  MagickBooleanType
    status;

  unsigned char
    *buffer;

  /*
    Receive into a private buffer and copy to data only after the MAC
    verifies, so forged or truncated data never reaches the pixel cache.
  */
  if (length > (MagickSizeType) MAGICK_SSIZE_MAX)
    return(MagickFalse);
  buffer=(unsigned char *) AcquireMagickMemory((size_t) MagickMax(length,1));
  if (buffer == (unsigned char *) NULL)
    return(MagickFalse);
  status=ReceiveDPCRecord(channel,DPCPayloadRecord,context,buffer,length,
    quantum);
  if ((status != MagickFalse) && (length != 0))
    (void) memcpy(data,buffer,(size_t) length);
  WipeDPCKey(buffer,(size_t) length);
  buffer=(unsigned char *) RelinquishMagickMemory(buffer);
  return(status);
}

static MagickBooleanType SendDPCStatus(DistributeCacheInfo *channel,
  const unsigned char *context,const MagickBooleanType status)
{
  unsigned char
    message[DPCStatusExtent];

  /*
    Tell the client how its command fared.  The status is authenticated and
    bound to the command, so it cannot be forged or attributed to another.
  */
  (void) PushDPCLong(message,status != MagickFalse ? 1U : 0U);
  return(SendDPCRecord(channel,DPCStatusRecord,context,message,sizeof(message),
    0,(unsigned char *) NULL));
}

static inline MagickBooleanType DPCWireToSize(const uint64_t wire,size_t *value)
{
  /*
    A peer with a wider word may send a value this host cannot represent.
  */
  if (wire > (uint64_t) MAGICK_SIZE_MAX)
    return(MagickFalse);
  *value=(size_t) wire;
  return(MagickTrue);
}

static inline MagickBooleanType DPCWireToOffset(const uint64_t wire,
  ssize_t *value)
{
  int64_t
    offset;

  /*
    Two's complement, whatever the host's own representation or word size.
  */
  if (wire <= (uint64_t) INT64_MAX)
    offset=(int64_t) wire;
  else
    offset=(-(int64_t) (~wire))-1;
  if ((offset > (int64_t) MAGICK_SSIZE_MAX) ||
      (offset < (int64_t) MAGICK_SSIZE_MIN))
    return(MagickFalse);
  *value=(ssize_t) offset;
  return(MagickTrue);
}

static MagickBooleanType ParseDPCCommand(const unsigned char *message,
  DPCCommand *command)
{
  const unsigned char
    *p = message;

  uint64_t
    height,
    length,
    width,
    x,
    y;

  command->command=(*p++);
  p=PopDPCLongLong(p,&width);
  p=PopDPCLongLong(p,&height);
  p=PopDPCLongLong(p,&x);
  p=PopDPCLongLong(p,&y);
  p=PopDPCLongLong(p,&length);
  if ((DPCWireToSize(width,&command->region.width) == MagickFalse) ||
      (DPCWireToSize(height,&command->region.height) == MagickFalse) ||
      (DPCWireToOffset(x,&command->region.x) == MagickFalse) ||
      (DPCWireToOffset(y,&command->region.y) == MagickFalse) ||
      (length > (uint64_t) MAGICK_SSIZE_MAX))
    return(MagickFalse);
  command->length=(MagickSizeType) length;
  return(MagickTrue);
}

static MagickBooleanType ParseDPCAttributes(Image *image,
  const unsigned char *message,const size_t length)
{
  const unsigned char
    *p = message;

  ssize_t
    i;

  uint32_t
    alpha_trait,
    colorspace,
    number_maps,
    quantum_extent,
    quantum_format,
    storage_class;

  uint64_t
    channels,
    columns,
    metacontent_extent,
    number_channels,
    rows;

  /*
    Deserialize and validate the image attributes of an open command.
  */
  if (length < DPCAttributesExtent)
    return(MagickFalse);
  p=PopDPCLong(p,&quantum_extent);
  p=PopDPCLong(p,&quantum_format);
  p=PopDPCLong(p,&storage_class);
  p=PopDPCLong(p,&colorspace);
  p=PopDPCLong(p,&alpha_trait);
  p=PopDPCLong(p,&number_maps);
  p=PopDPCLongLong(p,&channels);
  p=PopDPCLongLong(p,&columns);
  p=PopDPCLongLong(p,&rows);
  p=PopDPCLongLong(p,&number_channels);
  p=PopDPCLongLong(p,&metacontent_extent);
  /*
    Pixels travel as raw samples: both peers must agree on what a sample is.
  */
  if ((quantum_extent != (uint32_t) sizeof(Quantum)) ||
      (quantum_format != DPCQuantumFormat))
    return(MagickFalse);
  if ((number_maps > MaxPixelChannels) ||
      (length != (DPCAttributesExtent+DPCChannelMapExtent*(size_t)
       number_maps)))
    return(MagickFalse);
  if (((storage_class != (uint32_t) DirectClass) &&
       (storage_class != (uint32_t) PseudoClass)) ||
      (number_channels == 0) || (number_channels > MaxPixelChannels) ||
      (columns == 0) || (rows == 0))
    return(MagickFalse);  /* nonsensical attributes */
  if ((alpha_trait & ~((uint32_t) CopyPixelTrait | (uint32_t) UpdatePixelTrait |
       (uint32_t) BlendPixelTrait)) != 0)
    return(MagickFalse);
  if ((colorspace > (uint32_t) INT_MAX) ||
      ((uint64_t) ((ChannelType) channels) != channels))
    return(MagickFalse);
  if ((DPCWireToSize(columns,&image->columns) == MagickFalse) ||
      (DPCWireToSize(rows,&image->rows) == MagickFalse) ||
      (DPCWireToSize(metacontent_extent,&image->metacontent_extent) ==
       MagickFalse))
    return(MagickFalse);
  image->storage_class=(ClassType) storage_class;
  image->colorspace=(ColorspaceType) colorspace;
  image->alpha_trait=(PixelTrait) alpha_trait;
  image->channels=(ChannelType) channels;
  image->number_channels=(size_t) number_channels;
  /*
    The channel map comes from the peer and its offsets index pixel memory
    (e.g. virtual-pixel fills), so every entry must stay inside a pixel.
  */
  (void) memset(image->channel_map,0,MaxPixelChannels*
    sizeof(*image->channel_map));
  for (i=0; i < (ssize_t) number_maps; i++)
  {
    uint32_t
      channel,
      traits;

    uint64_t
      offset;

    p=PopDPCLong(p,&channel);
    p=PopDPCLong(p,&traits);
    p=PopDPCLongLong(p,&offset);
    if ((channel >= MaxPixelChannels) || (traits > (uint32_t) INT_MAX) ||
        (offset >= number_channels))
      return(MagickFalse);
    image->channel_map[i].channel=(PixelChannel) channel;
    image->channel_map[i].traits=(PixelTrait) traits;
    image->channel_map[i].offset=(ssize_t) offset;
  }
  return(MagickTrue);
}

static MagickBooleanType DestroyDistributeCache(SplayTreeInfo *registry,
  DistributeCacheInfo *channel,const unsigned char *context)
{
  MagickAddressType
    key = (MagickAddressType) channel->session_key;

  MagickBooleanType
    status;

  /*
    Destroy distributed pixel cache.
  */
  status=DeleteNodeFromSplayTree(registry,(const void *) key);
  if (SendDPCStatus(channel,context,status) == MagickFalse)
    return(MagickFalse);
  return(status);
}

static MagickBooleanType OpenDistributeCache(SplayTreeInfo *registry,
  DistributeCacheInfo *channel,const DPCCommand *command,
  const unsigned char *context,ExceptionInfo *exception)
{
  Image
    *image;

  MagickAddressType
    key = (MagickAddressType) channel->session_key;

  MagickBooleanType
    status;

  unsigned char
    message[DPCMaxAttributesExtent];

  /*
    Open distributed pixel cache.  The image attributes follow the command in
    a payload record, so they are authenticated like everything else.
  */
  if ((command->length < DPCAttributesExtent) ||
      (command->length > (MagickSizeType) sizeof(message)))
    {
      (void) SendDPCStatus(channel,context,MagickFalse);
      return(MagickFalse);
    }
  if (ReceiveDPCRecord(channel,DPCPayloadRecord,context,message,
        command->length,0) == MagickFalse)
    return(MagickFalse);
  status=MagickFalse;
  image=AcquireImage((ImageInfo *) NULL,exception);
  if (image != (Image *) NULL)
    {
      status=ParseDPCAttributes(image,message,(size_t) command->length);
      if (status != MagickFalse)
        status=SyncImagePixelCache(image,exception);
      if (status != MagickFalse)
        status=AddValueToSplayTree(registry,(const void *) key,image);
      if (status == MagickFalse)
        image=DestroyImage(image);
    }
  if (SendDPCStatus(channel,context,status) == MagickFalse)
    return(MagickFalse);
  return(status);
}

static inline MagickBooleanType ValidateDistributedPixelCache(
  const RectangleInfo *region,const size_t per_pixel,
  const MagickSizeType length)
{
  size_t
    extent = 0,
    pixels = 0;

  if (HeapOverflowSanityCheckGetSize(region->width,region->height,&pixels) != MagickFalse)
    return(MagickFalse);
  if (HeapOverflowSanityCheckGetSize(pixels,per_pixel,&extent) != MagickFalse)
    return(MagickFalse);
  if (length > (MagickSizeType) extent)
    return(MagickFalse);
  return(MagickTrue);
}

static inline MagickBooleanType ValidateDistributedPixelCacheRegion(
  const Image *image,const RectangleInfo *region)
{
  size_t
    extent = 0,
    rows;

  /*
    The region is chosen by the peer.  Hold it to the extents of the cache it
    opened, by the same rule the authentic pixel path applies (the region
    starts inside the image and its last pixel, in scan order, is inside the
    image).  Without this a read of a region unrelated to the image size is
    served from virtual pixels: the server stages width x height pixels and
    synthesizes every one of them, whatever the size of the image.
  */
  if ((region->width == 0) || (region->height == 0) || (region->x < 0) ||
      (region->y < 0) || ((size_t) region->x >= image->columns) ||
      ((size_t) region->y >= image->rows))
    return(MagickFalse);
  rows=image->rows-(size_t) region->y;
  if (region->height > rows)
    return(MagickFalse);
  if (HeapOverflowSanityCheckGetSize(rows-region->height+1,image->columns,
        &extent) != MagickFalse)
    return(MagickFalse);
  if (region->width > (extent-(size_t) region->x))
    return(MagickFalse);
  return(MagickTrue);
}

static MagickBooleanType ReadDistributeCache(SplayTreeInfo *registry,
  DistributeCacheInfo *channel,const DPCCommand *command,
  const unsigned char *context,ExceptionInfo *exception)
{
  const MagickBooleanType
    metacontent = command->command == 'R' ? MagickTrue : MagickFalse;

  const void
    *data;

  Image
    *image;

  MagickAddressType
    key = (MagickAddressType) channel->session_key;

  size_t
    per_pixel,
    quantum;

  /*
    Read distributed pixel cache pixels ('r') or metacontent ('R').
  */
  data=(const void *) NULL;
  per_pixel=0;
  quantum=0;
  image=(Image *) GetValueFromSplayTree(registry,(const void *) key);
  if (image != (Image *) NULL)
    {
      if (metacontent != MagickFalse)
        per_pixel=image->metacontent_extent;
      else
        {
          per_pixel=image->number_channels*sizeof(Quantum);
          quantum=sizeof(Quantum);
        }
    }
  if ((image != (Image *) NULL) &&
      (ValidateDistributedPixelCacheRegion(image,&command->region) !=
       MagickFalse) &&
      (ValidateDistributedPixelCache(&command->region,per_pixel,
        command->length) != MagickFalse) &&
      ((quantum == 0) || ((command->length % quantum) == 0)))
    {
      const Quantum
        *p;

      p=GetVirtualPixels(image,command->region.x,command->region.y,
        command->region.width,command->region.height,exception);
      if (p != (const Quantum *) NULL)
        data=metacontent != MagickFalse ? GetVirtualMetacontent(image) :
          (const void *) p;
    }
  if (data == (const void *) NULL)
    return(MagickFalse);
  /*
    The payload record is the reply: it is authenticated and bound to the
    command, so it needs no status record ahead of it.  A read that is
    refused ends the connection instead.
  */
  return(SendDPCRecord(channel,DPCPayloadRecord,context,data,command->length,
    quantum,(unsigned char *) NULL));
}

static void *RelinquishImageRegistry(void *image)
{
  return((void *) DestroyImageList((Image *) image));
}

static MagickBooleanType WriteDistributeCache(SplayTreeInfo *registry,
  DistributeCacheInfo *channel,const DPCCommand *command,
  const unsigned char *context,ExceptionInfo *exception)
{
  const MagickBooleanType
    metacontent = command->command == 'W' ? MagickTrue : MagickFalse;

  Image
    *image;

  MagickAddressType
    key = (MagickAddressType) channel->session_key;

  MagickBooleanType
    status;

  size_t
    per_pixel,
    quantum;

  void
    *data;

  /*
    Write distributed pixel cache pixels ('w') or metacontent ('W').
  */
  data=(void *) NULL;
  per_pixel=0;
  quantum=0;
  image=(Image *) GetValueFromSplayTree(registry,(const void *) key);
  if (image != (Image *) NULL)
    {
      if (metacontent != MagickFalse)
        per_pixel=image->metacontent_extent;
      else
        {
          per_pixel=image->number_channels*sizeof(Quantum);
          quantum=sizeof(Quantum);
        }
    }
  if ((image != (Image *) NULL) &&
      (ValidateDistributedPixelCacheRegion(image,&command->region) !=
       MagickFalse) &&
      (ValidateDistributedPixelCache(&command->region,per_pixel,
        command->length) != MagickFalse) &&
      ((quantum == 0) || ((command->length % quantum) == 0)))
    {
      Quantum
        *q;

      q=GetAuthenticPixels(image,command->region.x,command->region.y,
        command->region.width,command->region.height,exception);
      if (q != (Quantum *) NULL)
        data=metacontent != MagickFalse ? GetAuthenticMetacontent(image) :
          (void *) q;
    }
  if (data == (void *) NULL)
    {
      (void) SendDPCStatus(channel,context,MagickFalse);
      return(MagickFalse);
    }
  status=ReceiveDPCRecordVerified(channel,context,data,command->length,
    quantum);
  if (status != MagickFalse)
    status=SyncAuthenticPixels(image,exception);
  /*
    Acknowledge the write only once it is in the cache: the client learns of
    a rejected or failed write from this command, not from its next one.
  */
  if (SendDPCStatus(channel,context,status) == MagickFalse)
    return(MagickFalse);
  return(status);
}

static void AuthenticateDPCClient(void)
{
  LockDPCSemaphore();
  if (dpc_unauthenticated_clients != 0)
    dpc_unauthenticated_clients--;
  UnlockSemaphoreInfo(dpc_semaphore);
}

static void RelinquishDPCClient(const MagickBooleanType unauthenticated)
{
  LockDPCSemaphore();
  if ((unauthenticated != MagickFalse) && (dpc_unauthenticated_clients != 0))
    dpc_unauthenticated_clients--;
  if (dpc_clients != 0)
    dpc_clients--;
  UnlockSemaphoreInfo(dpc_semaphore);
}

static MagickBooleanType AuthenticateDPCChannel(DistributeCacheInfo *channel)
{
  double
    deadline;

  MagickBooleanType
    status;

  unsigned char
    client_proof[DPCMacLength],
    master_key[DPCMacLength],
    message[DPCNonceLength+DPCMacLength],
    server_proof[DPCMacLength],
    transcript[sizeof(DPCBanner)+2*DPCNonceLength];

  /*
    Send the banner and a random nonce, receive the client's nonce and proof,
    and answer with the server's proof only if the client's proof is good: a
    peer that does not hold the shared secret learns nothing derived from it.
  */
  (void) memcpy(transcript,DPCBanner,sizeof(DPCBanner));
  GetDPCNonce(transcript+sizeof(DPCBanner));
  if (dpc_send(channel->file,sizeof(DPCBanner)+DPCNonceLength,transcript) !=
      (MagickOffsetType) (sizeof(DPCBanner)+DPCNonceLength))
    return(MagickFalse);
  deadline=(double) time((time_t *) NULL)+DPCAuthenticationTimeout;
  if (dpc_receive_deadline(channel->file,sizeof(message),message,deadline) !=
      (MagickOffsetType) sizeof(message))
    return(MagickFalse);
  (void) memcpy(transcript+sizeof(DPCBanner)+DPCNonceLength,message,
    DPCNonceLength);
  if (GetDPCMasterKey(master_key) == MagickFalse)
    return(MagickFalse);
  status=DeriveDPCSessionKeys(master_key,transcript,sizeof(transcript),
    MagickTrue,channel,client_proof,server_proof);
  WipeDPCKey(master_key,sizeof(master_key));
  if ((status != MagickFalse) &&
      (mac_compare(message+DPCNonceLength,client_proof,DPCMacLength) != 0))
    status=MagickFalse;
  if ((status != MagickFalse) &&
      (dpc_send(channel->file,sizeof(server_proof),server_proof) !=
       (MagickOffsetType) sizeof(server_proof)))
    status=MagickFalse;
  WipeDPCKey(client_proof,sizeof(client_proof));
  WipeDPCKey(server_proof,sizeof(server_proof));
  if (status == MagickFalse)
    WipeDPCSessionKeys(channel);
  return(status);
}

static HANDLER_RETURN_TYPE DistributePixelCacheConnectionHandler(
  void *socket_arg)
{
  DistributeCacheInfo
    channel;

  ExceptionInfo
    *exception;

  MagickBooleanType
    status;

  MagickOffsetType
    count;

  SOCKET_TYPE
    client_socket,
    *client_socket_ptr = (SOCKET_TYPE *) socket_arg;

  SplayTreeInfo
    *registry;

  client_socket=(*client_socket_ptr);
  client_socket_ptr=(SOCKET_TYPE *) RelinquishMagickMemory(client_socket_ptr);
  /*
    Authenticate the client and establish the session keys.
  */
  (void) memset(&channel,0,sizeof(channel));
  channel.file=(int) client_socket;
  channel.signature=MagickCoreSignature;
  if (AuthenticateDPCChannel(&channel) == MagickFalse)
    {
      CLOSE_SOCKET(client_socket);
      RelinquishDPCClient(MagickTrue);
      return(HANDLER_RETURN_VALUE);
    }
  AuthenticateDPCClient();
  exception=AcquireExceptionInfo();
  registry=NewSplayTree((int (*)(const void *,const void *)) NULL,
    (void *(*)(void *)) NULL,RelinquishImageRegistry);
  /*
    Command loop.
  */
  for (status=MagickFalse; ; )
  {
    DPCCommand
      command;

    unsigned char
      record[DPCMacLength+DPCCommandExtent];

    /*
      Wait for the next command, however long that takes; once it starts to
      arrive, the rest of the command record is due promptly.
    */
    count=dpc_receive(client_socket,1,record);
    if (count != 1)
      break;
    count=dpc_receive_deadline(client_socket,sizeof(record)-1,record+1,
      (double) time((time_t *) NULL)+DPCAuthenticationTimeout);
    if (count != (MagickOffsetType) (sizeof(record)-1))
      break;
    /*
      Every command is authenticated and sequenced: one that was forged,
      altered, replayed, or reordered ends the connection.  The record MAC is
      the context that binds the payload and the reply to this command.
    */
    if (OpenDPCRecord(&channel,DPCCommandRecord,(const unsigned char *) NULL,
          record,record+DPCMacLength,DPCCommandExtent,0) == MagickFalse)
      break;
    if (ParseDPCCommand(record+DPCMacLength,&command) == MagickFalse)
      {
        (void) SendDPCStatus(&channel,record,MagickFalse);
        break;
      }
    switch (command.command)
    {
      case 'o':
      {
        status=OpenDistributeCache(registry,&channel,&command,record,
          exception);
        break;
      }
      case 'r':
      case 'R':
      {
        status=ReadDistributeCache(registry,&channel,&command,record,
          exception);
        break;
      }
      case 'w':
      case 'W':
      {
        status=WriteDistributeCache(registry,&channel,&command,record,
          exception);
        break;
      }
      case 'd':
      {
        status=DestroyDistributeCache(registry,&channel,record);
        break;
      }
      default:
      {
        /*
          Unknown command: say so and drop the connection.
        */
        (void) SendDPCStatus(&channel,record,MagickFalse);
        status=MagickFalse;
        break;
      }
    }
    if ((status == MagickFalse) || (command.command == 'd'))
      break;
  }
  CLOSE_SOCKET(client_socket);
  WipeDPCSessionKeys(&channel);
  exception=DestroyExceptionInfo(exception);
  registry=DestroySplayTree(registry);
  RelinquishDPCClient(MagickFalse);
  return(HANDLER_RETURN_VALUE);
}

static size_t GetDPCPolicyLimit(const char *name,const size_t default_limit)
{
  char
    policy_name[MagickPathExtent],
    *policy_value;

  size_t
    limit;

  limit=default_limit;
  (void) FormatLocaleString(policy_name,MagickPathExtent,"cache:%s",name);
  policy_value=GetPolicyValue(policy_name);
  if (policy_value != (char *) NULL)
    {
      char
        *q;

      unsigned long
        policy_limit;

      errno=0;
      policy_limit=strtoul(policy_value,&q,10);
      if ((errno == 0) && (q != policy_value) && (policy_limit != 0))
        limit=(size_t) policy_limit;
      policy_value=DestroyString(policy_value);
    }
  return(limit);
}

static size_t GetMaxDPCClients(void)
{
  return(GetDPCPolicyLimit("max-dpc-clients",DPCMaxClientWorkers));
}

static size_t GetMaxDPCUnauthenticatedClients(void)
{
  size_t
    client_workers,
    unauthenticated_workers;

  client_workers=GetMaxDPCClients();
  unauthenticated_workers=GetDPCPolicyLimit("max-dpc-unauthenticated-clients",
    DPCMaxUnauthenticatedClientWorkers);
  return(MagickMin(unauthenticated_workers,client_workers));
}

static MagickBooleanType AcquireDPCClientWorker(void)
{
  MagickBooleanType
    status;

  size_t
    max_dpc_clients,
    unauthenticated_worker_limit;

  status=MagickFalse;
  max_dpc_clients=GetMaxDPCClients();
  unauthenticated_worker_limit=GetMaxDPCUnauthenticatedClients();
  LockDPCSemaphore();
  if ((dpc_clients < max_dpc_clients) &&
      (dpc_unauthenticated_clients < unauthenticated_worker_limit))
    {
      dpc_clients++;
      dpc_unauthenticated_clients++;
      status=MagickTrue;
    }
  UnlockSemaphoreInfo(dpc_semaphore);
  return(status);
}

#if !defined(MAGICKCORE_HAVE_WINSOCK2)
static SOCKET_TYPE ListenUnixSocket(const char *path)
{
  int
    error,
    status;

  mode_t
    mask;

  SOCKET_TYPE
    probe_socket,
    server_socket;

  struct sockaddr_un
    address;

  struct stat
    attributes;

  /*
    Bind a Unix domain socket that only the owner can connect to.
  */
  (void) memset(&address,0,sizeof(address));
  address.sun_family=AF_UNIX;
  if (strlen(path) >= sizeof(address.sun_path))
    return((SOCKET_TYPE) -1);
  (void) CopyMagickString(address.sun_path,path,sizeof(address.sun_path));
  if (lstat(path,&attributes) == 0)
    {
      /*
        Replace a stale socket, never a regular file or a live server.
      */
      if (S_ISSOCK(attributes.st_mode) == 0)
        return((SOCKET_TYPE) -1);
      probe_socket=(SOCKET_TYPE) socket(AF_UNIX,SOCK_STREAM,0);
      if (probe_socket == -1)
        return((SOCKET_TYPE) -1);
      status=connect(probe_socket,(struct sockaddr *) &address,
        (socklen_t) sizeof(address));
      error=errno;
      CLOSE_SOCKET(probe_socket);
      if ((status == 0) || (error != ECONNREFUSED))
        return((SOCKET_TYPE) -1);
      (void) unlink(path);
    }
  server_socket=(SOCKET_TYPE) socket(AF_UNIX,SOCK_STREAM,0);
  if (server_socket == -1)
    return((SOCKET_TYPE) -1);
  SetSocketReceiveTimeout(server_socket,5.0);
  /*
    The umask is process wide, which is safe here: the server is still single
    threaded when it binds.
  */
  mask=umask(0177);
  status=bind(server_socket,(struct sockaddr *) &address,
    (socklen_t) sizeof(address));
  (void) umask(mask);
  if (status == -1)
    {
      CLOSE_SOCKET(server_socket);
      return((SOCKET_TYPE) -1);
    }
  return(server_socket);
}
#endif

MagickExport void DistributePixelCacheServer(const int port,
  ExceptionInfo *exception)
{
  char
    service[MagickPathExtent],
    *unix_path;

  MagickBooleanType
    unix_socket;

  int
    status;

#if defined(MAGICKCORE_THREAD_SUPPORT)
  pthread_attr_t
    attributes;

  pthread_t
    thread_id;
#elif defined(_MSC_VER)
  DWORD
    threadID;

  HANDLE
    thread_handle;
#else
  Not implemented!
#endif

  SOCKET_TYPE
    server_socket;

  struct addrinfo
    *p;

  struct addrinfo
    hint,
    *result;

  struct sockaddr_in
    address;

  /*
    Launch distributed pixel cache server.
  */
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  magick_unreferenced(exception);
  {
    unsigned char
      master_key[DPCMacLength];

    /*
      Derive the master key now, rather than on the first connection.
    */
    if (GetDPCMasterKey(master_key) == MagickFalse)
      ThrowFatalException(CacheFatalError,"no shared secret");
    WipeDPCKey(master_key,sizeof(master_key));
  }
#if defined(MAGICKCORE_HAVE_WINSOCK2)
  InitializeWinsock2(MagickFalse);
#endif
  unix_socket=MagickFalse;
  unix_path=GetPolicyValue("cache:unix-socket");
  if (unix_path != (char *) NULL)
    {
#if !defined(MAGICKCORE_HAVE_WINSOCK2)
      server_socket=ListenUnixSocket(unix_path);
      unix_path=DestroyString(unix_path);
      if (server_socket == -1)
        ThrowFatalException(CacheFatalError,"UnableToBind");
      unix_socket=MagickTrue;
#else
      unix_path=DestroyString(unix_path);
      ThrowFatalException(CacheFatalError,"UnableToBind");
#endif
    }
  else
    {
      (void) memset(&hint,0,sizeof(hint));
      hint.ai_family=AF_INET;
      hint.ai_socktype=SOCK_STREAM;
      hint.ai_flags=AI_PASSIVE;
      (void) FormatLocaleString(service,MagickPathExtent,"%d",port);
      status=getaddrinfo(NULL,service,&hint,&result);
      if (status != 0)
        ThrowFatalException(CacheFatalError,"UnableToListen");
      server_socket=(SOCKET_TYPE) 0;
      for (p=result; p != NULL; p=p->ai_next)
      {
        int
          one = 1;

        server_socket=(SOCKET_TYPE) socket(p->ai_family,p->ai_socktype,
          p->ai_protocol);
        if (server_socket == -1)
          continue;
        status=setsockopt(server_socket,SOL_SOCKET,SO_REUSEADDR,(char *) &one,
          (socklen_t) sizeof(one));
        if (status == -1)
          {
            CLOSE_SOCKET(server_socket);
            continue;
          }
        SetSocketReceiveTimeout(server_socket,5.0);
        status=bind(server_socket,p->ai_addr,(socklen_t) p->ai_addrlen);
        if (status == -1)
          {
            CLOSE_SOCKET(server_socket);
            continue;
          }
        break;
      }
      if (p == (struct addrinfo *) NULL)
        ThrowFatalException(CacheFatalError,"UnableToBind");
      freeaddrinfo(result);
    }
  status=listen(server_socket,DPCPendingConnections);
  if (status != 0)
    ThrowFatalException(CacheFatalError,"UnableToListen");
#if defined(MAGICKCORE_THREAD_SUPPORT)
  pthread_attr_init(&attributes);
  pthread_attr_setdetachstate(&attributes,PTHREAD_CREATE_DETACHED);
#endif
  for ( ; ; )
  {
    SOCKET_TYPE
      client_socket,
      *client_socket_ptr;

    socklen_t
      length = (socklen_t) sizeof(address);

    client_socket=(SOCKET_TYPE) accept(server_socket,(struct sockaddr *)
      &address,&length);
    if (client_socket == -1)
      {
        /*
          A timeout, an interrupt, or a peer that gave up is routine.  Any
          other failure (e.g. no file descriptors left) persists and returns
          at once: back off rather than spin on it.
        */
#if defined(MAGICKCORE_HAVE_WINSOCK2)
        int
          error = WSAGetLastError();

        if ((error != WSAEINTR) && (error != WSAEWOULDBLOCK) &&
            (error != WSAETIMEDOUT) && (error != WSAECONNRESET))
#else
        if ((errno != EINTR) && (errno != EAGAIN) && (errno != EWOULDBLOCK) &&
            (errno != ECONNABORTED))
#endif
          MagickDelay(DPCAcceptBackoff);
        continue;
      }
    if (AcquireDPCClientWorker() == MagickFalse)
      {
        CLOSE_SOCKET(client_socket);
        continue;
      }
    client_socket_ptr=(SOCKET_TYPE *) AcquireMagickMemory(sizeof(SOCKET_TYPE));
    if (client_socket_ptr == (SOCKET_TYPE *) NULL)
      {
        /*
          Refuse this connection; the pending ones were left queued (and the
          loop spinning) when the allocation was tried before accept().
        */
        CLOSE_SOCKET(client_socket);
        RelinquishDPCClient(MagickTrue);
        MagickDelay(DPCAcceptBackoff);
        continue;
      }
    *client_socket_ptr=client_socket;
    SetSocketNoSigPipe(*client_socket_ptr);
    SetSocketReceiveTimeout(*client_socket_ptr,5.0);
    if (unix_socket == MagickFalse)
      {
        SetSocketNoDelay(*client_socket_ptr);
        SetSocketKeepAlive(*client_socket_ptr);
      }
#if defined(MAGICKCORE_THREAD_SUPPORT)
    status=pthread_create(&thread_id,&attributes,
      DistributePixelCacheConnectionHandler,(void *) client_socket_ptr);
    if (status != 0)
      {
        CLOSE_SOCKET(*client_socket_ptr);
        RelinquishDPCClient(MagickTrue);
        client_socket_ptr=(SOCKET_TYPE *) RelinquishMagickMemory(
          client_socket_ptr);
        continue;
      }
#elif defined(_MSC_VER)
    thread_handle=CreateThread(0,0,DistributePixelCacheConnectionHandler,
      (void *) client_socket_ptr,0,&threadID);
    if (thread_handle == (HANDLE) NULL)
      {
        CLOSE_SOCKET(*client_socket_ptr);
        RelinquishDPCClient(MagickTrue);
        client_socket_ptr=(SOCKET_TYPE *) RelinquishMagickMemory(
          client_socket_ptr);
        continue;
      }
    (void) CloseHandle(thread_handle);  /* detached: don't leak the handle */
#else
    Not implemented!
#endif
  }
}
#endif

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+  D i s t r i b u t e C a c h e T e r m i n u s                              %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  DistributeCacheTerminus() destroys the Distributed Cache.
%
*/
MagickPrivate void DistributeCacheTerminus(void)
{
#ifdef MAGICKCORE_HAVE_WINSOCK2
  if (winsock_semaphore == (SemaphoreInfo *) NULL)
    ActivateSemaphoreInfo(&winsock_semaphore);
  LockSemaphoreInfo(winsock_semaphore);
  if (wsaData != (WSADATA *) NULL)
    {
      WSACleanup();
      wsaData=(WSADATA *) RelinquishMagickMemory((void *) wsaData);
    }
  UnlockSemaphoreInfo(winsock_semaphore);
  RelinquishSemaphoreInfo(&winsock_semaphore);
#endif
#if defined(MAGICKCORE_HAVE_DISTRIBUTE_CACHE)
  WipeDPCKey(dpc_master_key,sizeof(dpc_master_key));
  dpc_master_key_valid=MagickFalse;
  if (dpc_semaphore != (SemaphoreInfo *) NULL)
    RelinquishSemaphoreInfo(&dpc_semaphore);
#endif
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   G e t D i s t r i b u t e C a c h e F i l e                               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  GetDistributeCacheFile() returns the file associated with this
%  DistributeCacheInfo structure.
%
%  The format of the GetDistributeCacheFile method is:
%
%      int GetDistributeCacheFile(const DistributeCacheInfo *server_info)
%
%  A description of each parameter follows:
%
%    o server_info: the distributed cache info.
%
*/
MagickPrivate int GetDistributeCacheFile(const DistributeCacheInfo *server_info)
{
  assert(server_info != (DistributeCacheInfo *) NULL);
  assert(server_info->signature == MagickCoreSignature);
  return(server_info->file);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   G e t D i s t r i b u t e C a c h e H o s t n a m e                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  GetDistributeCacheHostname() returns the hostname associated with this
%  DistributeCacheInfo structure.
%
%  The format of the GetDistributeCacheHostname method is:
%
%      const char *GetDistributeCacheHostname(
%        const DistributeCacheInfo *server_info)
%
%  A description of each parameter follows:
%
%    o server_info: the distributed cache info.
%
*/
MagickPrivate const char *GetDistributeCacheHostname(
  const DistributeCacheInfo *server_info)
{
  assert(server_info != (DistributeCacheInfo *) NULL);
  assert(server_info->signature == MagickCoreSignature);
  return(server_info->hostname);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   G e t D i s t r i b u t e C a c h e P o r t                               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  GetDistributeCachePort() returns the port associated with this
%  DistributeCacheInfo structure.
%
%  The format of the GetDistributeCachePort method is:
%
%      int GetDistributeCachePort(const DistributeCacheInfo *server_info)
%
%  A description of each parameter follows:
%
%    o server_info: the distributed cache info.
%
*/
MagickPrivate int GetDistributeCachePort(const DistributeCacheInfo *server_info)
{
  assert(server_info != (DistributeCacheInfo *) NULL);
  assert(server_info->signature == MagickCoreSignature);
  return(server_info->port);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   O p e n D i s t r i b u t e P i x e l C a c h e                           %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  OpenDistributePixelCache() opens a pixel cache on a remote server.
%
%  The format of the OpenDistributePixelCache method is:
%
%      MagickBooleanType *OpenDistributePixelCache(
%        DistributeCacheInfo *server_info,Image *image)
%
%  A description of each parameter follows:
%
%    o server_info: the distributed cache info.
%
%    o image: the image.
%
*/
MagickPrivate MagickBooleanType OpenDistributePixelCache(
  DistributeCacheInfo *server_info,Image *image)
{
  ssize_t
    i;

  unsigned char
    context[DPCMacLength],
    message[DPCMaxAttributesExtent],
    *p;

  /*
    Open distributed pixel cache.
  */
  assert(server_info != (DistributeCacheInfo *) NULL);
  assert(server_info->signature == MagickCoreSignature);
  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  /*
    Serialize image attributes (see ValidatePixelCacheMorphology()), led by
    what a pixel sample is on this host so the server can refuse a mismatch.
  */
  p=message;
  p=PushDPCLong(p,(uint32_t) sizeof(Quantum));
  p=PushDPCLong(p,DPCQuantumFormat);
  p=PushDPCLong(p,(uint32_t) image->storage_class);
  p=PushDPCLong(p,(uint32_t) image->colorspace);
  p=PushDPCLong(p,(uint32_t) image->alpha_trait);
  p=PushDPCLong(p,(uint32_t) MaxPixelChannels);
  p=PushDPCLongLong(p,(uint64_t) image->channels);
  p=PushDPCLongLong(p,(uint64_t) image->columns);
  p=PushDPCLongLong(p,(uint64_t) image->rows);
  p=PushDPCLongLong(p,(uint64_t) image->number_channels);
  p=PushDPCLongLong(p,(uint64_t) image->metacontent_extent);
  for (i=0; i < (ssize_t) MaxPixelChannels; i++)
  {
    p=PushDPCLong(p,(uint32_t) image->channel_map[i].channel);
    p=PushDPCLong(p,(uint32_t) image->channel_map[i].traits);
    p=PushDPCLongLong(p,(uint64_t) ((int64_t) image->channel_map[i].offset));
  }
  if (SendDPCCommand(server_info,'o',(const RectangleInfo *) NULL,
        (MagickSizeType) (p-message),context) == MagickFalse)
    return(MagickFalse);
  if (SendDPCRecord(server_info,DPCPayloadRecord,context,message,
        (MagickSizeType) (p-message),0,(unsigned char *) NULL) == MagickFalse)
    return(MagickFalse);
  return(ReceiveDPCStatus(server_info,context));
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   R e a d D i s t r i b u t e P i x e l C a c h e M e t a c o n t e n t     %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ReadDistributePixelCacheMetacontents() reads metacontent from the specified
%  region of the distributed pixel cache.
%
%  The format of the ReadDistributePixelCacheMetacontents method is:
%
%      MagickOffsetType ReadDistributePixelCacheMetacontents(
%        DistributeCacheInfo *server_info,const RectangleInfo *region,
%        const MagickSizeType length,unsigned char *metacontent)
%
%  A description of each parameter follows:
%
%    o server_info: the distributed cache info.
%
%    o image: the image.
%
%    o region: read the metacontent from this region of the image.
%
%    o length: the length in bytes of the metacontent.
%
%    o metacontent: read these metacontent from the pixel cache.
%
*/
MagickPrivate MagickOffsetType ReadDistributePixelCacheMetacontent(
  DistributeCacheInfo *server_info,const RectangleInfo *region,
  const MagickSizeType length,unsigned char *metacontent)
{
  unsigned char
    context[DPCMacLength];

  /*
    Read distributed pixel cache metacontent.
  */
  assert(server_info != (DistributeCacheInfo *) NULL);
  assert(server_info->signature == MagickCoreSignature);
  assert(region != (RectangleInfo *) NULL);
  assert(metacontent != (unsigned char *) NULL);
  if (length > (MagickSizeType) MAGICK_SSIZE_MAX)
    return(-1);
  if (SendDPCCommand(server_info,'R',region,length,context) == MagickFalse)
    return(-1);
  /*
    The server answers with the metacontent, authenticated and bound to this
    command; it closes the connection if it refuses the request.
  */
  if (ReceiveDPCRecord(server_info,DPCPayloadRecord,context,metacontent,length,
        0) == MagickFalse)
    return(-1);
  return((MagickOffsetType) length);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   R e a d D i s t r i b u t e P i x e l C a c h e P i x e l s               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ReadDistributePixelCachePixels() reads pixels from the specified region of
%  the distributed pixel cache.
%
%  The format of the ReadDistributePixelCachePixels method is:
%
%      MagickOffsetType ReadDistributePixelCachePixels(
%        DistributeCacheInfo *server_info,const RectangleInfo *region,
%        const MagickSizeType length,unsigned char *magick_restrict pixels)
%
%  A description of each parameter follows:
%
%    o server_info: the distributed cache info.
%
%    o image: the image.
%
%    o region: read the pixels from this region of the image.
%
%    o length: the length in bytes of the pixels.
%
%    o pixels: read these pixels from the pixel cache.
%
*/
MagickPrivate MagickOffsetType ReadDistributePixelCachePixels(
  DistributeCacheInfo *server_info,const RectangleInfo *region,
  const MagickSizeType length,unsigned char *magick_restrict pixels)
{
  unsigned char
    context[DPCMacLength];

  /*
    Read distributed pixel cache pixels.
  */
  assert(server_info != (DistributeCacheInfo *) NULL);
  assert(server_info->signature == MagickCoreSignature);
  assert(region != (RectangleInfo *) NULL);
  assert(pixels != (unsigned char *) NULL);
  if (length > (MagickSizeType) MAGICK_SSIZE_MAX)
    return(-1);
  if (SendDPCCommand(server_info,'r',region,length,context) == MagickFalse)
    return(-1);
  /*
    The server answers with the pixels, authenticated and bound to this
    command; it closes the connection if it refuses the request.
  */
  if (ReceiveDPCRecord(server_info,DPCPayloadRecord,context,pixels,length,
        sizeof(Quantum)) == MagickFalse)
    return(-1);
  return((MagickOffsetType) length);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   R e l i n q u i s h D i s t r i b u t e P i x e l C a c h e               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  RelinquishDistributePixelCache() frees resources acquired with
%  OpenDistributePixelCache().
%
%  The format of the RelinquishDistributePixelCache method is:
%
%      MagickBooleanType RelinquishDistributePixelCache(
%        DistributeCacheInfo *server_info)
%
%  A description of each parameter follows:
%
%    o server_info: the distributed cache info.
%
*/
MagickPrivate MagickBooleanType RelinquishDistributePixelCache(
  DistributeCacheInfo *server_info)
{
  unsigned char
    context[DPCMacLength];

  /*
    Delete distributed pixel cache.
  */
  assert(server_info != (DistributeCacheInfo *) NULL);
  assert(server_info->signature == MagickCoreSignature);
  if (SendDPCCommand(server_info,'d',(const RectangleInfo *) NULL,0,context) ==
      MagickFalse)
    return(MagickFalse);
  return(ReceiveDPCStatus(server_info,context));
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   W r i t e D i s t r i b u t e P i x e l C a c h e M e t a c o n t e n t   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  WriteDistributePixelCacheMetacontents() writes image metacontent to the
%  specified region of the distributed pixel cache.
%
%  The format of the WriteDistributePixelCacheMetacontents method is:
%
%      MagickOffsetType WriteDistributePixelCacheMetacontents(
%        DistributeCacheInfo *server_info,const RectangleInfo *region,
%        const MagickSizeType length,const unsigned char *metacontent)
%
%  A description of each parameter follows:
%
%    o server_info: the distributed cache info.
%
%    o image: the image.
%
%    o region: write the metacontent to this region of the image.
%
%    o length: the length in bytes of the metacontent.
%
%    o metacontent: write these metacontent to the pixel cache.
%
*/
MagickPrivate MagickOffsetType WriteDistributePixelCacheMetacontent(
  DistributeCacheInfo *server_info,const RectangleInfo *region,
  const MagickSizeType length,const unsigned char *metacontent)
{
  unsigned char
    context[DPCMacLength];

  /*
    Write distributed pixel cache metacontent.
  */
  assert(server_info != (DistributeCacheInfo *) NULL);
  assert(server_info->signature == MagickCoreSignature);
  assert(region != (RectangleInfo *) NULL);
  assert(metacontent != (const unsigned char *) NULL);
  if (length > (MagickSizeType) MAGICK_SSIZE_MAX)
    return(-1);
  if (SendDPCCommand(server_info,'W',region,length,context) == MagickFalse)
    return(-1);
  if (SendDPCRecord(server_info,DPCPayloadRecord,context,metacontent,length,
        0,(unsigned char *) NULL) == MagickFalse)
    return(-1);
  /*
    The write is done only when the server says it is in the cache.
  */
  if (ReceiveDPCStatus(server_info,context) == MagickFalse)
    return(-1);
  return((MagickOffsetType) length);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   W r i t e D i s t r i b u t e P i x e l C a c h e P i x e l s             %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  WriteDistributePixelCachePixels() writes image pixels to the specified
%  region of the distributed pixel cache.
%
%  The format of the WriteDistributePixelCachePixels method is:
%
%      MagickBooleanType WriteDistributePixelCachePixels(
%        DistributeCacheInfo *server_info,const RectangleInfo *region,
%        const MagickSizeType length,
%        const unsigned char *magick_restrict pixels)
%
%  A description of each parameter follows:
%
%    o server_info: the distributed cache info.
%
%    o image: the image.
%
%    o region: write the pixels to this region of the image.
%
%    o length: the length in bytes of the pixels.
%
%    o pixels: write these pixels to the pixel cache.
%
*/
MagickPrivate MagickOffsetType WriteDistributePixelCachePixels(
  DistributeCacheInfo *server_info,const RectangleInfo *region,
  const MagickSizeType length,const unsigned char *magick_restrict pixels)
{
  unsigned char
    context[DPCMacLength];

  /*
    Write distributed pixel cache pixels.
  */
  assert(server_info != (DistributeCacheInfo *) NULL);
  assert(server_info->signature == MagickCoreSignature);
  assert(region != (RectangleInfo *) NULL);
  assert(pixels != (const unsigned char *) NULL);
  if (length > (MagickSizeType) MAGICK_SSIZE_MAX)
    return(-1);
  if (SendDPCCommand(server_info,'w',region,length,context) == MagickFalse)
    return(-1);
  if (SendDPCRecord(server_info,DPCPayloadRecord,context,pixels,length,
        sizeof(Quantum),(unsigned char *) NULL) == MagickFalse)
    return(-1);
  /*
    The write is done only when the server says it is in the cache.
  */
  if (ReceiveDPCStatus(server_info,context) == MagickFalse)
    return(-1);
  return((MagickOffsetType) length);
}
