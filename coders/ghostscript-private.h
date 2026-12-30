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
#ifndef MAGICK_GHOSTSCRIPT_PRIVATE_H
#define MAGICK_GHOSTSCRIPT_PRIVATE_H

#include "MagickCore/delegate.h"
#include "MagickCore/delegate-private.h"
#include "MagickCore/exception-private.h"
#include "MagickCore/image-private.h"
#include "MagickCore/policy.h"
#include "MagickCore/profile-private.h"
#include "MagickCore/utility-private.h"
#include "coders/bytebuffer-private.h"

/*
  Expand %d, %o and %x scene specifiers (with optional width) in format into
  filename, which must hold at least MagickPathExtent bytes.  Returns the
  length of the result, or 0 on failure (filename is then an empty string).
*/
static inline size_t AppendImageFilenameScene(const char *format,int value,char *filename)
{
  char
    *p = filename,
    pattern[MagickPathExtent];

  const char
    *cursor = format;

  assert(format != (const char *) NULL);
  assert(filename != (char *) NULL);
  *filename='\0';
  while ((*cursor != '\0') && ((p-filename) < ((ssize_t) MagickPathExtent-1)))
  {
    const char
      *specifier_start,
      *start;

    if (*cursor != '%')
      {
        *p++=(*cursor++);
        continue;
      }
    start=cursor++;  /* Skip '%' */
    if (*cursor == '%')
      {
        *p++='%';
        cursor++;
        continue;
      }
    specifier_start=cursor;
    while (isdigit((int) ((unsigned char) *cursor)) != 0)
      cursor++;
    if ((*cursor == 'd') || (*cursor == 'o') || (*cursor == 'x'))
      {
        const char
          *specifier_end = cursor+1;

        if (IsValidFormatSpecifier(specifier_start,specifier_end) != MagickFalse)
          {
            char
              format_specifier[MagickPathExtent];

            size_t
              length = (size_t) (cursor-specifier_start),
              pattern_length;

            ssize_t
              count;

            (void) snprintf(format_specifier,sizeof(format_specifier),"%%%.*s%c",(int) length,
              specifier_start,*cursor);
            count=FormatLocaleString(pattern,sizeof(pattern),format_specifier,value);
            pattern_length=strlen(pattern);
            if ((count <= 0) || ((size_t) count != pattern_length) ||
                ((p-filename+(ssize_t) pattern_length) >= MagickPathExtent))
              {
                *filename='\0';
                return(0);
              }
            (void) CopyMagickString(p,pattern,(size_t) (MagickPathExtent-(p-filename)));
            p+=pattern_length;
            cursor++;
            continue;
          }
        else
          {
            /*
              Invalid specifier - treat as literal.
            */
            cursor=start;
            *p++=(*cursor++);
            continue;
          }
      }
    /*
      Invalid or unsupported specifier - treat as literal.
    */
    cursor=start;
    *p++=(*cursor++);
  }
  if (*cursor != '\0')
    {
      /*
        Output would not fit; do not return a silently truncated filename.
      */
      *filename='\0';
      return(0);
    }
  *p='\0';
  return((size_t) (p-filename));
}

#if defined(MAGICKCORE_GS_DELEGATE) || defined(MAGICKCORE_WINDOWS_SUPPORT)
static inline int MagickDLLCall GhostscriptDelegateMessage(void *handle,const char *message,
  int length)
{
  char
    **messages;

  ssize_t
    offset;

  offset=0;
  messages=(char **) handle;
  if ((messages == (char **) NULL) || (message == (const char *) NULL) || (length <= 0))
    return(0);
  if (*messages == (char *) NULL)
    *messages=(char *) AcquireQuantumMemory((size_t) length+1,
      sizeof(**messages));
  else
    {
      offset=(ssize_t) strlen(*messages);
      *messages=(char *) ResizeQuantumMemory(*messages,(size_t) (offset+length+1),
        sizeof(**messages));
    }
  if (*messages == (char *) NULL)
    return(0);
  (void) memcpy(*messages+offset,message,(size_t) length);
  (*messages)[length+offset] ='\0';
  return(length);
}

static inline double GhostscriptVersion(const GhostInfo *ghost_info)
{
  gsapi_revision_t
    revision;

  if (ghost_info->revision == (int (MagickDLLCall *)(gsapi_revision_t *,int)) NULL)
    return(0.0);
  if ((ghost_info->revision)(&revision,(int) sizeof(revision)) != 0)
    return(0.0);
  if (revision.revision > 1000)
    return((double) revision.revision/1000.0);
  return((double) revision.revision/100.0);
}

/*
  Return the argument portion of a delegate command (everything after the program name).
  Never returns NULL.
*/
static inline const char *GhostscriptCommandArguments(const char *command)
{
  const char
    *args_start;

  if (*command != '"')
    args_start=strchr(command,' ');
  else
    {
      args_start=strchr(command+1,'"');
      if (args_start != (const char *) NULL)
        args_start++;
    }
  if (args_start == (const char *) NULL)
    return("");
  return(args_start);
}
#endif

/*
  Create a directory that only Ghostscript writes to, and return the template for the names of the
  rendered pages.
*/
static inline MagickBooleanType AcquireGhostscriptDirectory(char *directory,char *filename)
{
  *directory='\0';
  if (AcquireUniqueFilename(filename) == MagickFalse)
    return(MagickFalse);
  (void) RelinquishUniqueFileResource(filename);
#if !defined(MAGICKCORE_WINDOWS_SUPPORT)
  if (mkdir(filename,0700) == -1)
    return(MagickFalse);
  (void) CopyMagickString(directory,filename,MagickPathExtent);
  (void) ConcatenateMagickString(filename,"/",MagickPathExtent);
#endif
  (void) ConcatenateMagickString(filename,"%d",MagickPathExtent);
  return(MagickTrue);
}

static inline void RelinquishGhostscriptDirectory(const char *directory)
{
#if !defined(MAGICKCORE_WINDOWS_SUPPORT)
  char
    path[MagickPathExtent];

  DIR
    *entries;

  struct dirent
    *entry;

  /*
    Ghostscript cannot create directories in it, so there are only files to remove.
  */
  if (*directory == '\0')
    return;
  entries=opendir(directory);
  if (entries != (DIR *) NULL)
    {
      while ((entry=readdir(entries)) != (struct dirent *) NULL)
        if ((LocaleCompare(entry->d_name,".") != 0) && (LocaleCompare(entry->d_name,"..") != 0))
          {
            (void) FormatLocaleString(path,MagickPathExtent,"%s/%s",directory,entry->d_name);
            (void) remove_utf8(path);
          }
      (void) closedir(entries);
    }
  (void) rmdir(directory);
#else
  (void) directory;
#endif
}

static inline MagickBooleanType ExecuteGhostscriptCommand(const MagickBooleanType verbose,
  const char *command,const char *directory,char *message,ExceptionInfo *exception)
{
  int
    status;

  status=SandboxDelegateCommand(verbose,command,directory,message,exception);
  if (status == 0)
    return(MagickTrue);
  if (status < 0)
    return(MagickFalse);
  (void) ThrowMagickException(exception,GetMagickModule(),DelegateError,"FailedToExecuteCommand",
    "`%s' (%d)",command,status);
  return(MagickFalse);
}

static inline MagickBooleanType InvokeGhostscriptDelegate(const MagickBooleanType verbose,
  const char *command,const char *directory,char *message,ExceptionInfo *exception)
{
#if defined(MAGICKCORE_GS_DELEGATE) || defined(MAGICKCORE_WINDOWS_SUPPORT)
  char
    **argv,
    *errors;

  const char
    *args_start;

  const GhostInfo
    *ghost_info;

  gs_main_instance
    *interpreter;

  int
    argc,
    code,
    status;

  ssize_t
    i;

#if defined(MAGICKCORE_WINDOWS_SUPPORT)
  ghost_info=NTGhostscriptDLLVectors();
  if (ghost_info == (const GhostInfo *) NULL)
    return(ExecuteGhostscriptCommand(verbose,command,directory,message,exception));
#else
  GhostInfo
    ghost_info_struct;

  ghost_info=(&ghost_info_struct);
  (void) memset(&ghost_info_struct,0,sizeof(ghost_info_struct));
  ghost_info_struct.delete_instance=(void (*)(gs_main_instance *)) gsapi_delete_instance;
  ghost_info_struct.exit=(int (*)(gs_main_instance *)) gsapi_exit;
  ghost_info_struct.new_instance=(int (*)(gs_main_instance **,void *)) gsapi_new_instance;
  ghost_info_struct.init_with_args=(int (*)(gs_main_instance *,int,char **)) gsapi_init_with_args;
  ghost_info_struct.run_string=(int (*)(gs_main_instance *,const char *,int,int *))
    gsapi_run_string;
  ghost_info_struct.set_arg_encoding=(int (*)(gs_main_instance*, int)) gsapi_set_arg_encoding;
  ghost_info_struct.set_stdio=(int (*)(gs_main_instance *,int (*)(void *,char *,int),
    int (*)(void *,const char *,int),int (*)(void *, const char *, int))) gsapi_set_stdio;
  ghost_info_struct.revision=(int (MagickDLLCall *)(gsapi_revision_t *,int)) gsapi_revision;
#endif
  if (verbose != MagickFalse)
    {
      (void) fprintf(stdout,"[ghostscript library %.2f]",GhostscriptVersion(ghost_info));
      (void) fputs(GhostscriptCommandArguments(command),stdout);
    }
  interpreter=(gs_main_instance *) NULL;
  errors=(char *) NULL;
  status=(ghost_info->new_instance)(&interpreter,(void *) &errors);
  if (status < 0)
    return(ExecuteGhostscriptCommand(verbose,command,directory,message,exception));
  code=0;
  argv=StringToArgv(command,&argc);
  if (argv == (char **) NULL)
    {
      (ghost_info->delete_instance)(interpreter);
      (void) ThrowMagickException(exception,GetMagickModule(),ResourceLimitError,
        "MemoryAllocationFailed","`%s'",command);
      return(MagickFalse);
    }
  if ((argc < 2) ||
      (IsRightsAuthorized(DelegatePolicyDomain,ExecutePolicyRights,argv[1]) == MagickFalse))
    {
      /*
        The in-process library bypasses ExternalDelegateCommand(), so apply
        the same delegate policy check to the program name (e.g. gs).
      */
      (void) ThrowMagickException(exception,GetMagickModule(),PolicyError,"NotAuthorized","`%s'",
        argc < 2 ? command : argv[1]);
      (ghost_info->delete_instance)(interpreter);
      for (i=0; i < (ssize_t) argc; i++)
        argv[i]=DestroyString(argv[i]);
      argv=(char **) RelinquishMagickMemory(argv);
      return(MagickFalse);
    }
  (void) (ghost_info->set_stdio)(interpreter,(int (MagickDLLCall *)(void *,char *,int)) NULL,
    GhostscriptDelegateMessage,GhostscriptDelegateMessage);
  if (ghost_info->set_arg_encoding != (int (MagickDLLCall *)(gs_main_instance *,int)) NULL)
    (void) (ghost_info->set_arg_encoding)(interpreter,1);
  status=(ghost_info->init_with_args)(interpreter,argc-1,argv+1);
  if (status == 0)
    status=(ghost_info->run_string)(interpreter,"systemdict /start get exec\n",0,&code);
  (ghost_info->exit)(interpreter);
  (ghost_info->delete_instance)(interpreter);
  for (i=0; i < (ssize_t) argc; i++)
    argv[i]=DestroyString(argv[i]);
  argv=(char **) RelinquishMagickMemory(argv);
  if (status != 0)
    {
      args_start=GhostscriptCommandArguments(command);
      if (status == -101) /* quit */
        (void) FormatLocaleString(message,MagickPathExtent,"[ghostscript library %.2f]%s: %s",
          GhostscriptVersion(ghost_info),args_start,(errors != (char *) NULL) ? errors : "");
      else
        {
          (void) ThrowMagickException(exception,GetMagickModule(),DelegateError,
            "PostscriptDelegateFailed","`[ghostscript library %.2f]%s': %s",
            GhostscriptVersion(ghost_info),args_start,(errors != (char *) NULL) ? errors : "");
          if (errors != (char *) NULL)
            errors=DestroyString(errors);
          (void) LogMagickEvent(CoderEvent,GetMagickModule(),
            "Ghostscript returns status %d, exit code %d",status,code);
          return(MagickFalse);
        }
    }
  if (errors != (char *) NULL)
    errors=DestroyString(errors);
  return(MagickTrue);
#else
  return(ExecuteGhostscriptCommand(verbose,command,directory,message,exception));
#endif
}

/*
  Check that Ghostscript rendered the page to a raster image.  Anything else, for example a script
  from a document that took control of Ghostscript, must not be read.
*/
static inline MagickBooleanType IsGhostscriptRendered(const char *path)
{
  static const struct
  {
    const char
      *magick;

    size_t
      length;
  } formats[] =
  {
    { "\211PNG", 4 }, { "BM", 2 }, { "II*\0", 4 }, { "MM\0*", 4 }, { "8BPS", 4 },
    { "\377\330\377", 3 }, { "\012\002", 2 }, { "\012\005", 2 }
  };

  FILE
    *file;

  size_t
    length;

  ssize_t
    i;

  struct stat
    attributes;

  unsigned char
    magick[4];

  if ((path == (const char *) NULL) || (*path == '\0'))
    return(MagickFalse);
  if ((GetPathAttributes(path,&attributes) == MagickFalse) || (S_ISREG(attributes.st_mode) == 0))
    return(MagickFalse);
  file=fopen_utf8(path,"rb");
  if (file == (FILE *) NULL)
    return(MagickFalse);
  length=fread(magick,1,sizeof(magick),file);
  (void) fclose(file);
  if ((length > 2) && (*magick == 'P') && (magick[1] >= '1') && (magick[1] <= '7'))
    return(MagickTrue);
  for (i=0; i < (ssize_t) (sizeof(formats)/sizeof(*formats)); i++)
    if ((length >= formats[i].length) &&
        (memcmp(magick,formats[i].magick,formats[i].length) == 0))
      return(MagickTrue);
  return(MagickFalse);
}

static inline void ReadGhostScriptXMPProfile(MagickByteBuffer *buffer,StringInfo **profile,
  ExceptionInfo *exception)
{
#define BeginXMPPacket  "?xpacket begin="
#define EndXMPPacket  "<?xpacket end="

  char
    *p;

  int
    c;

  MagickBooleanType
    found_end,
    status;

  size_t
    length;

  ssize_t
    count;

  status=CompareMagickByteBuffer(buffer,BeginXMPPacket,strlen(BeginXMPPacket));
  if (status == MagickFalse)
    return;
  if (*profile != (StringInfo *) NULL)
    *profile=DestroyStringInfo(*profile);
  length=8192;
  *profile=AcquireProfileStringInfo("xmp",length,exception);
  if (*profile == (StringInfo *) NULL)
    return;
  found_end=MagickFalse;
  p=(char *) GetStringInfoDatum(*profile);
  *p++='<';
  count=1;
  for (c=ReadMagickByteBuffer(buffer); c != EOF; c=ReadMagickByteBuffer(buffer))
  {
    if (count == (ssize_t) length)
      {
        if (length > (((size_t) SSIZE_MAX) >> 1))
          break;
        length<<=1;
        SetStringInfoLength(*profile,length);
        p=(char *) GetStringInfoDatum(*profile)+count;
      }
    count++;
    *p++=(char) c;
    if (found_end == MagickFalse)
      found_end=CompareMagickByteBuffer(buffer,EndXMPPacket,strlen(EndXMPPacket));
    else
      {
        if (c == (int) '>')
          break;
      }
  }
  /*
    ReadPDFImage() scans the profile as a C string: make room for the
    terminator first, then trim the reported length back to the payload.
  */
  SetStringInfoLength(*profile,(size_t) count+1);
  GetStringInfoDatum(*profile)[count]='\0';
  SetStringInfoLength(*profile,(size_t) count);
}

static inline char *EscapeParenthesis(const char *source,const size_t max_length,
  ExceptionInfo *exception)
{
  char
    *destination,
    *q;

  const char
    *end,
    *p;

  size_t
    length;

  assert(source != (const char *) NULL);
  length=0;
  end=source;
  for (p=source; *p != '\0'; p++)
  {
    size_t
      count;

    count=((*p == '\\') || (*p == '(') || (*p == ')')) ? 2 : 1;
    if ((~length < count) || ((length+count) > max_length))
      break;
    length+=count;
    end=p+1;
  }
  if (*end != '\0')
    {
      /*
        Do not cut a multi-byte UTF-8 sequence in half.
      */
      while ((end > source) && ((((unsigned char) *end) & 0xc0) == 0x80))
        end--;
      (void) ThrowMagickException(exception,GetMagickModule(),CoderWarning,"LabelTruncated",
        "`%g'",(double) max_length);
    }
  destination=(char *) NULL;
  if (~length >= (MagickPathExtent-1))
    destination=(char *) AcquireQuantumMemory(length+MagickPathExtent,sizeof(*destination));
  if (destination == (char *) NULL)
    ThrowFatalException(ResourceLimitFatalError,"UnableToEscapeString");
  *destination='\0';
  q=destination;
  for (p=source; p < end; p++)
  {
    if ((*p == '\\') || (*p == '(') || (*p == ')'))
      *q++='\\';
    *q++=(*p);
  }
  *q='\0';
  return(destination);
}

#endif
