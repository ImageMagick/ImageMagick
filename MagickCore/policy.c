/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                  PPPP    OOO   L      IIIII   CCCC  Y   Y                   %
%                  P   P  O   O  L        I    C       Y Y                    %
%                  PPPP   O   O  L        I    C        Y                     %
%                  P      O   O  L        I    C        Y                     %
%                  P       OOO   LLLLL  IIIII   CCCC    Y                     %
%                                                                             %
%                                                                             %
%                         MagickCore Policy Methods                           %
%                                                                             %
%                              Software Design                                %
%                                   Cristy                                    %
%                                 July 1992                                   %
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
*/

/*
  Include declarations.
*/
#include "MagickCore/studio.h"
#include "MagickCore/cache-private.h"
#include "MagickCore/client.h"
#include "MagickCore/configure.h"
#include "MagickCore/configure-private.h"
#include "MagickCore/exception.h"
#include "MagickCore/exception-private.h"
#include "MagickCore/linked-list-private.h"
#include "MagickCore/magick-private.h"
#include "MagickCore/memory_.h"
#include "MagickCore/memory-private.h"
#include "MagickCore/monitor.h"
#include "MagickCore/monitor-private.h"
#include "MagickCore/option.h"
#include "MagickCore/policy.h"
#include "MagickCore/policy-private.h"
#include "MagickCore/resource_.h"
#include "MagickCore/resource-private.h"
#include "MagickCore/semaphore.h"
#include "MagickCore/stream-private.h"
#include "MagickCore/string_.h"
#include "MagickCore/string-private.h"
#include "MagickCore/token.h"
#include "MagickCore/timer-private.h"
#include "MagickCore/utility.h"
#include "MagickCore/utility-private.h"
#include "MagickCore/xml-tree.h"
#include "MagickCore/xml-tree-private.h"
#if defined(MAGICKCORE_XML_DELEGATE)
#  include <libxml/parser.h>
#  include <libxml/tree.h>
#endif

/*
  Define declarations.
*/
#define PolicyFilename  "policy.xml"

/*
  Typedef declarations.
*/
typedef enum
{
  SystemPolicyOrigin,   /* administrator, e.g. /etc/ImageMagick-7/policy.xml */
  UserPolicyOrigin,     /* e.g. $HOME/.config/ImageMagick/policy.xml or ./policy.xml */
  RuntimePolicyOrigin,  /* SetMagickSecurityPolicy() */
  NumberPolicyOrigins
} PolicyOrigin;

struct _PolicyInfo
{
  char
    *path;

  PolicyDomain
    domain;

  PolicyRights
    rights;

  char
    *name,
    *pattern,
    *value;

  MagickBooleanType
    exempt,
    stealth,
    debug;

  PolicyOrigin
    origin;  /* any origin but the system may restrict, not grant */

  SemaphoreInfo
    *semaphore;

  size_t
    signature;
};

typedef struct _PolicyMapInfo
{
  const PolicyDomain
    domain;

  const PolicyRights
    rights;

  const char
    *name,
    *pattern,
    *value;
} PolicyMapInfo;

/*
  Static declarations.
*/
static const PolicyMapInfo
  PolicyMap[] =
  {
    { UndefinedPolicyDomain, UndefinedPolicyRights, (const char *) NULL, (const char *) NULL,
      (const char *) NULL }
  };

static LinkedListInfo
  *policy_cache = (LinkedListInfo *) NULL;

static SemaphoreInfo
  *policy_semaphore = (SemaphoreInfo *) NULL;

/*
  Forward declarations.
*/
static MagickBooleanType
  IsPolicyCacheInstantiated(ExceptionInfo *),
  LoadPolicyCache(LinkedListInfo *,const char *,const char *,const size_t,ExceptionInfo *);

static void
  ClampPolicyValue(LinkedListInfo *,PolicyInfo *),
  *DestroyPolicyElement(void *);

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%  A c q u i r e P o l i c y C a c h e                                        %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  AcquirePolicyCache() caches one or more policy configurations which provides
%  a mapping between policy attributes and a policy name.
%  It returns NULL if a policy configuration fails to load.
%
%  The format of the AcquirePolicyCache method is:
%
%      LinkedListInfo *AcquirePolicyCache(const char *filename,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o filename: the policy configuration file name.
%
%    o exception: return any errors or warnings in this structure.
%
*/

#if !defined(MAGICKCORE_ZERO_CONFIGURATION_SUPPORT)
static MagickBooleanType LoadUserPolicyCache(LinkedListInfo *cache,const StringInfo *option,
  ExceptionInfo *exception)
{
  LinkedListInfo
    *user_policies;

  MagickBooleanType
    status;

  PolicyInfo
    *p;

  /*
    Load to a separate list so that any policy the file pulls in with an
    <include/> element is attributed to the user as well.
  */
  user_policies=NewLinkedList(0);
  status=LoadPolicyCache(user_policies,(const char *)GetStringInfoDatum(option),
    GetStringInfoPath(option),0,exception);
  while (status != MagickFalse)
  {
    p=(PolicyInfo *) RemoveElementFromLinkedList(user_policies,0);
    if (p == (PolicyInfo *) NULL)
      break;
    p->origin=UserPolicyOrigin;
    ClampPolicyValue(cache,p);
    status=AppendValueToLinkedList(cache,p);
    if (status == MagickFalse)
      {
        (void) ThrowMagickException(exception,GetMagickModule(),ResourceLimitError,
          "MemoryAllocationFailed","`%s'",p->name == (char *) NULL ? "" : p->name);
        (void) DestroyPolicyElement(p);
      }
  }
  user_policies=DestroyLinkedList(user_policies,DestroyPolicyElement);
  return(status);
}
#endif

static LinkedListInfo *AcquirePolicyCache(const char *filename,ExceptionInfo *exception)
{
  LinkedListInfo
    *cache;

  MagickBooleanType
    status;

  ssize_t
    i;

  /*
    Load external policy map.
  */
  cache=NewLinkedList(0);
  if (cache == (LinkedListInfo *) NULL)
    return((LinkedListInfo *) NULL);
  status=MagickTrue;
#if defined(MAGICKCORE_ZERO_CONFIGURATION_SUPPORT)
  magick_unreferenced(filename);
  status=LoadPolicyCache(cache,ZeroConfigurationPolicy,"[zero-configuration]",0,exception);
#else
  {
    const StringInfo
      *option;

    LinkedListInfo
      *options;

    /*
      Load the system policies first, then the per-user policies, including any
      in the current directory.  The latter are not under the control of the
      administrator: they may restrict what the system policies permit, but
      never grant what they deny.
    */
    options=GetConfigureOptions(filename,exception);
    option=(const StringInfo *) GetNextValueInLinkedList(options);
    while (option != (const StringInfo *) NULL)
    {
      if (IsUserConfigureFile(GetStringInfoPath(option),filename) == MagickFalse)
        {
          status=LoadPolicyCache(cache,(const char *) GetStringInfoDatum(option),
            GetStringInfoPath(option),0,exception);
          if (status == MagickFalse)
            break;
        }
      option=(const StringInfo *) GetNextValueInLinkedList(options);
    }
    if (status != MagickFalse)
      {
        ResetLinkedListIterator(options);
        option=(const StringInfo *) GetNextValueInLinkedList(options);
        while (option != (const StringInfo *) NULL)
        {
          if (IsUserConfigureFile(GetStringInfoPath(option),filename) != MagickFalse)
            {
              status=LoadUserPolicyCache(cache,option,exception);
              if (status == MagickFalse)
                break;
            }
          option=(const StringInfo *) GetNextValueInLinkedList(options);
        }
      }
    options=DestroyConfigureOptions(options);
  }
#endif
  if (status == MagickFalse)
    {
      cache=DestroyLinkedList(cache,DestroyPolicyElement);
      CatchException(exception);
      return((LinkedListInfo *) NULL);
    }
  /*
    Load built-in policy map.
  */
  for (i=0; i < (ssize_t) (sizeof(PolicyMap)/sizeof(*PolicyMap)); i++)
  {
    const PolicyMapInfo
      *p;

    PolicyInfo
      *policy_info;

    p=PolicyMap+i;
    policy_info=(PolicyInfo *) AcquireMagickMemory(sizeof(*policy_info));
    if (policy_info == (PolicyInfo *) NULL)
      {
        (void) ThrowMagickException(exception,GetMagickModule(),ResourceLimitError,
          "MemoryAllocationFailed","`%s'",p->name == (char *) NULL ? "" : p->name);
        CatchException(exception);
        continue;
      }
    (void) memset(policy_info,0,sizeof(*policy_info));
    policy_info->path=(char *) "[built-in]";
    policy_info->domain=p->domain;
    policy_info->rights=p->rights;
    policy_info->name=(char *) p->name;
    policy_info->pattern=(char *) p->pattern;
    policy_info->value=(char *) p->value;
    policy_info->exempt=MagickTrue;
    policy_info->signature=MagickCoreSignature;
    status=AppendValueToLinkedList(cache,policy_info);
    if (status == MagickFalse)
      {
        policy_info=(PolicyInfo *) RelinquishMagickMemory(policy_info);
        (void) ThrowMagickException(exception,GetMagickModule(),ResourceLimitError,
          "MemoryAllocationFailed","`%s'",p->name == (char *) NULL ? "" : p->name);
        CatchException(exception);
      }
  }
  return(cache);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   G e t P o l i c y I n f o                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  GetPolicyInfo() searches the policy list for the specified name and if found
%  returns attributes for that policy.
%
%  The format of the GetPolicyInfo method is:
%
%      PolicyInfo *GetPolicyInfo(const char *name,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o name: the policy name.
%
%    o exception: return any errors or warnings in this structure.
%
*/
static PolicyInfo *GetPolicyInfo(const char *name,ExceptionInfo *exception)
{
  char
    policyname[MagickPathExtent],
    *q;

  ElementInfo
    *p;

  PolicyDomain
    domain;

  PolicyInfo
    *policy;

  assert(exception != (ExceptionInfo *) NULL);
  if (IsPolicyCacheInstantiated(exception) == MagickFalse)
    return((PolicyInfo *) NULL);
  /*
    Strip names of whitespace in O(n) single pass.
  */
  *policyname='\0';
  if (name != (const char *) NULL)
    {
      const char
        *src;

      char
        *dst;

      dst=policyname;
      for (src=name; (*src != '\0') && ((dst-policyname) < (MagickPathExtent-1)); src++)
      {
        if (isspace((int) ((unsigned char) *src)) == 0)
          *dst++=(*src);
      }
      *dst='\0';
    }
  /*
    Strip domain from policy name (e.g. resource:map).
  */
  domain=UndefinedPolicyDomain;
  for (q=policyname; *q != '\0'; q++)
  {
    ssize_t
      parsed_domain;

    if (*q != ':')
      continue;
    *q='\0';
    parsed_domain=ParseCommandOption(MagickPolicyDomainOptions,MagickTrue,policyname);
    if (parsed_domain >= 0)
      domain=(PolicyDomain) parsed_domain;
    (void) memmove(policyname,q+1,strlen(q+1)+1);
    break;
  }
  /*
    Search for policy tag (last matching policy wins).
  */
  policy=(PolicyInfo *) NULL;
  LockSemaphoreInfo(policy_semaphore);
  p=GetHeadElementInLinkedList(policy_cache);
  if ((name == (const char *) NULL) || (LocaleCompare(name,"*") == 0))
    {
      if (p != (ElementInfo *) NULL)
        policy=(PolicyInfo *) p->value;
      UnlockSemaphoreInfo(policy_semaphore);
      return(policy);
    }
  while (p != (ElementInfo *) NULL)
  {
    PolicyInfo
      *candidate;

    candidate=(PolicyInfo *) p->value;
    if ((candidate->name != (char *) NULL) && ((domain == UndefinedPolicyDomain) ||
        (candidate->domain == domain)) && (LocaleCompare(policyname,candidate->name) == 0))
      policy=candidate;
    p=p->next;
  }
  UnlockSemaphoreInfo(policy_semaphore);
  return(policy);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   G e t P o l i c y I n f o L i s t                                         %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  GetPolicyInfoList() returns any policies that match the specified pattern.
%
%  The format of the GetPolicyInfoList function is:
%
%      const PolicyInfo **GetPolicyInfoList(const char *pattern,
%        size_t *number_policies,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o pattern: Specifies a pointer to a text string containing a pattern.
%
%    o number_policies:  returns the number of policies in the list.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport const PolicyInfo **GetPolicyInfoList(const char *pattern,
  size_t *number_policies,ExceptionInfo *exception)
{
  const PolicyInfo
    **policies;

  ElementInfo
    *p;

  size_t
    capacity;

  ssize_t
    i;

  assert(pattern != (char *) NULL);
  assert(number_policies != (size_t *) NULL);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",pattern);
  *number_policies=0;
  if (IsPolicyCacheInstantiated(exception) == MagickFalse)
    return((const PolicyInfo **) NULL);
  LockSemaphoreInfo(policy_semaphore);
  capacity=(size_t) GetNumberOfElementsInLinkedList(policy_cache)+1UL;
  policies=(const PolicyInfo **) AcquireQuantumMemory(capacity,sizeof(*policies));
  if (policies == (const PolicyInfo **) NULL)
    {
      UnlockSemaphoreInfo(policy_semaphore);
      return((const PolicyInfo **) NULL);
    }
  p=GetHeadElementInLinkedList(policy_cache);
  for (i=0; (p != (ElementInfo *) NULL) && ((size_t) i < (capacity-1UL)); )
  {
    const PolicyInfo
      *policy;

    policy=(const PolicyInfo *) p->value;
    if ((policy->stealth == MagickFalse) &&
        (((policy->name == (char *) NULL) &&
          ((pattern == (const char *) NULL) || (*pattern == '\0') ||
           (LocaleCompare(pattern,"*") == 0))) ||
         ((policy->name != (char *) NULL) &&
          (GlobExpression(policy->name,pattern,MagickFalse) != MagickFalse))))
      policies[i++]=policy;
    p=p->next;
  }
  UnlockSemaphoreInfo(policy_semaphore);
  if (i == 0)
    policies=(const PolicyInfo **) RelinquishMagickMemory((void*) policies);
  else
    policies[i]=(PolicyInfo *) NULL;
  *number_policies=(size_t) i;
  return(policies);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   G e t P o l i c y L i s t                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  GetPolicyList() returns any policies that match the specified pattern.
%
%  The format of the GetPolicyList function is:
%
%      char **GetPolicyList(const char *pattern,size_t *number_policies,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o pattern: a pointer to a text string containing a pattern.
%
%    o number_policies:  returns the number of policies in the list.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static char *AcquirePolicyString(const char *source,const size_t pad)
{
  char
    *destination;

  size_t
    length;

  length=0;
  if (source != (char *) NULL)
    length+=strlen(source);
  destination=(char *) NULL;
  if (~length >= pad)
    destination=(char *) AcquireMagickMemory((length+pad)*sizeof(*destination));
  if (destination == (char *) NULL)
    ThrowFatalException(ResourceLimitFatalError,"UnableToAcquireString");
  if (source != (char *) NULL)
    (void) memcpy(destination,source,length*sizeof(*destination));
  destination[length]='\0';
  return(destination);
}

MagickExport char **GetPolicyList(const char *pattern,size_t *number_policies,
  ExceptionInfo *exception)
{
  char
    **policies;

  const ElementInfo
    *p;

  size_t
    capacity;

  ssize_t
    i;

  assert(pattern != (char *) NULL);
  assert(number_policies != (size_t *) NULL);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",pattern);
  *number_policies=0;
  if (IsPolicyCacheInstantiated(exception) == MagickFalse)
    return((char **) NULL);
  LockSemaphoreInfo(policy_semaphore);
  capacity=(size_t) GetNumberOfElementsInLinkedList(policy_cache)+1UL;
  policies=(char **) AcquireQuantumMemory(capacity,sizeof(*policies));
  if (policies == (char **) NULL)
    {
      UnlockSemaphoreInfo(policy_semaphore);
      return((char **) NULL);
    }
  p=GetHeadElementInLinkedList(policy_cache);
  for (i=0; (p != (ElementInfo *) NULL) && ((size_t) i < (capacity-1UL)); )
  {
    const PolicyInfo
      *policy;

    policy=(const PolicyInfo *) p->value;
    if ((policy->stealth == MagickFalse) && (policy->name != (char *) NULL) &&
        (GlobExpression(policy->name,pattern,MagickFalse) != MagickFalse))
      policies[i++]=AcquirePolicyString(policy->name,1);
    p=p->next;
  }
  UnlockSemaphoreInfo(policy_semaphore);
  if (i == 0)
    policies=(char **) RelinquishMagickMemory(policies);
  else
    policies[i]=(char *) NULL;
  *number_policies=(size_t) i;
  return(policies);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   G e t P o l i c y V a l u e                                               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  GetPolicyValue() returns the value associated with the named policy.
%
%  The format of the GetPolicyValue method is:
%
%      char *GetPolicyValue(const char *name)
%
%  A description of each parameter follows:
%
%    o name:  The name of the policy.
%
*/
MagickExport char *GetPolicyValue(const char *name)
{
  char
    *result;

  const PolicyInfo
    *policy_info;

  ExceptionInfo
    *exception;

  assert(name != (const char *) NULL);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",name);
  exception=AcquireExceptionInfo();
  policy_info=GetPolicyInfo(name,exception);
  exception=DestroyExceptionInfo(exception);
  if (policy_info == (PolicyInfo *) NULL)
    return((char *) NULL);
  result=(char *) NULL;
  LockSemaphoreInfo(policy_semaphore);
  if ((policy_info->value != (const char *) NULL) && (*policy_info->value != '\0'))
    result=AcquirePolicyString(policy_info->value,1);
  UnlockSemaphoreInfo(policy_semaphore);
  return(result);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   I s P a t h A u t h o r i z e d                                           %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  IsPathAuthorized() determines if the specified path is authorized based on
%  the current policy settings.
%
%  The format of the IsPathAuthorized method is:
%
%      MagickBooleanType IsPathAuthorized(const PolicyRights rights, 
%        const char *path)
%
%  A description of each parameter follows.
%
%    o rights: The policy rights to check.
%
%    o path: The path to check.
%
*/

static inline MagickBooleanType IsPolicyPathSeparator(const char c)
{
#if defined(MAGICKCORE_WINDOWS_SUPPORT)
  if ((c == '/') || (c == '\\'))
    return(MagickTrue);
#endif
  return(c == *DirectorySeparator ? MagickTrue : MagickFalse);
}

static inline MagickBooleanType IsPathContainsSymlink(const char *path)
{
  char
    partial[MagickPathExtent];

  const char
    *p;

  ssize_t
    offset = 0;

  if (path == (const char *) NULL)
    return(MagickFalse);
  *partial='\0';
  p=path;
  if (IsPolicyPathSeparator(*p) != MagickFalse)
    {
      /*
        Path starts with a directory separator, include it.
      */
      if ((offset+1) >= (ssize_t) sizeof(partial))
        return(MagickTrue);
      partial[offset++]=(*DirectorySeparator);
      p++;
      partial[offset]='\0';
    }
  while (*p != '\0')
  {
    char
      component[MagickPathExtent];

    ssize_t
      i = 0;

    /*
      Copy next component into a temporary buffer; fail closed if oversized.
    */
    while ((*p != '\0') && (IsPolicyPathSeparator(*p) == MagickFalse))
    {
      if ((i+1) >= (ssize_t) sizeof(component))
        return(MagickTrue);
      component[i++]=(*p++);
    }
    component[i]='\0';
    if (i == 0)
      {
        /*
          Skip repeated separators.
        */
        if (IsPolicyPathSeparator(*p) != MagickFalse)
          p++;
        continue;
      }
    if ((offset > 0) && (partial[offset-1] != *DirectorySeparator))
      {
        /*
          Append separator if needed.
        */
        if ((offset+1) >= (ssize_t) sizeof(partial))
          return(MagickTrue);
        partial[offset++]=(*DirectorySeparator);
        partial[offset]='\0';
      }
    /*
      Append component; fail closed on buffer overflow.
    */
    if ((offset+i) >= (ssize_t) sizeof(partial))
      return(MagickTrue);
    (void) memcpy(partial+offset,component,(size_t) i);
    offset+=i;
    partial[offset]='\0';
    if (*p != '\0')
      {
        /*
          Check whether this prefix is a symlink.
        */
        if (is_symlink_utf8(partial) != MagickFalse)
          return(MagickTrue);
      }
    /*
      Skip separator.
    */
    if (IsPolicyPathSeparator(*p) != MagickFalse)
      p++;
  }
  return(MagickFalse);
}

MagickExport MagickBooleanType IsPathAuthorized(const PolicyRights rights,
  const char *path)
{
  MagickBooleanType
    status,
    symlink_follow_allowed;

  if (path == (const char *) NULL)
    return(MagickFalse);
  symlink_follow_allowed=IsRightsAuthorizedByName(SystemPolicyDomain,"symlink",rights,"follow");
  status=IsRightsAuthorized(PathPolicyDomain,rights,path);
  if ((status != MagickFalse) && (symlink_follow_allowed == MagickFalse))
    {
      if ((is_symlink_utf8(path) != MagickFalse) || (IsPathContainsSymlink(path) != MagickFalse))
        status=MagickFalse;
    }
  if (status != MagickFalse)
    status=IsFileResourceIdentityValid(path);
  return(status);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   I s P o l i c y C a c h e I n s t a n t i a t e d                         %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  IsPolicyCacheInstantiated() determines if the policy list is instantiated.
%  If not, it instantiates the list and returns it.
%
%  The format of the IsPolicyInstantiated method is:
%
%      MagickBooleanType IsPolicyCacheInstantiated(ExceptionInfo *exception)
%
%  A description of each parameter follows.
%
%    o exception: return any errors or warnings in this structure.
%
*/
static MagickBooleanType IsPolicyCacheInstantiated(ExceptionInfo *exception)
{
  if (policy_cache == (LinkedListInfo *) NULL)
    {
      (void) GetMaxMemoryRequest();  /* avoid OMP deadlock */
      if (policy_semaphore == (SemaphoreInfo *) NULL)
        ActivateSemaphoreInfo(&policy_semaphore);
      LockSemaphoreInfo(policy_semaphore);
      if (policy_cache == (LinkedListInfo *) NULL)
        policy_cache=AcquirePolicyCache(PolicyFilename,exception);
      UnlockSemaphoreInfo(policy_semaphore);
    }
  return(policy_cache != (LinkedListInfo *) NULL ? MagickTrue : MagickFalse);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   I s R i g h t s A u t h o r i z e d                                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  IsRightsAuthorized() returns MagickTrue if the policy authorizes the
%  requested rights for the specified domain.
%
%  Policy evaluation uses a "last match wins" model.  Be careful when adding
%  new rules: any later policy can override earlier denies or allows. Place
%  broad deny rules first, followed by specific exceptions, and review
%  ordering to avoid accidental authorization.
%
%  "Last match wins" applies among policies of the same origin: the system
%  (administrator) policies, the per-user policies (e.g.
%  $HOME/.config/ImageMagick/policy.xml), and those added at runtime with
%  SetMagickSecurityPolicy().  Every origin must authorize the request, so
%  per-user and runtime policies can restrict rights but never grant a right the
%  system policies deny.
%
%  The format of the IsRightsAuthorized method is:
%
%      MagickBooleanType IsRightsAuthorized(const PolicyDomain domain,
%        const PolicyRights rights,const char *pattern)
%
%  A description of each parameter follows:
%
%    o domain: the policy domain.
%
%    o rights: the policy rights.
%
%    o pattern: the pattern.
%
*/

static MagickBooleanType IsPathPolicyMatch(const char *path,const char *pattern)
{
#if defined(MAGICKCORE_WINDOWS_SUPPORT) && !defined(__CYGWIN__)
  char
    *normalized_path,
    *normalized_pattern,
    *p;

  MagickBooleanType
    match;

  if ((path == (const char *) NULL) || (pattern == (const char *) NULL))
    return(MagickFalse);
  normalized_path=AcquireString(path);
  normalized_pattern=AcquireString(pattern);
  for (p=normalized_path; *p != '\0'; p++)
    if (*p == '\\')
      *p='/';
  for (p=normalized_pattern; *p != '\0'; p++)
    if (*p == '\\')
      *p='/';
  match=GlobExpression(normalized_path,normalized_pattern,MagickFalse);
  normalized_path=DestroyString(normalized_path);
  normalized_pattern=DestroyString(normalized_pattern);
  return(match);
#else
  if ((path == (const char *) NULL) || (pattern == (const char *) NULL))
    return(MagickFalse);
  return(GlobExpression(path,pattern,MagickFalse));
#endif
}

static inline MagickBooleanType IsPolicyRightsGranted(const PolicyRights requested,
  const PolicyRights granted)
{
  if (((requested & ReadPolicyRights) != 0) && ((granted & ReadPolicyRights) == 0))
    return(MagickFalse);
  if (((requested & WritePolicyRights) != 0) && ((granted & WritePolicyRights) == 0))
    return(MagickFalse);
  if (((requested & ExecutePolicyRights) != 0) && ((granted & ExecutePolicyRights) == 0))
    return(MagickFalse);
  return(MagickTrue);
}

MagickExport MagickBooleanType IsRightsAuthorizedByName(const PolicyDomain domain,const char *name,
  const PolicyRights rights,const char *pattern)
{
  char
    *canonical_directory = (char *) NULL,
    *canonical_path = (char *) NULL,
    *canonical_candidate = (char *) NULL,
    directory[MagickPathExtent],
    filename[MagickPathExtent],
    given_path[MagickPathExtent],
    *resolved_path = (char *) NULL;

  ElementInfo
    *p;

  ExceptionInfo
    *exception;

  MagickBooleanType
    matched_any[NumberPolicyOrigins],
    paths_provisioned = MagickFalse,
    resolved_matched_any[NumberPolicyOrigins],
    status;

  PolicyRights
    effective_rights[NumberPolicyOrigins],
    resolved_rights[NumberPolicyOrigins];

  ssize_t
    i;

  for (i=0; i < (ssize_t) NumberPolicyOrigins; i++)
  {
    matched_any[i]=MagickFalse;
    resolved_matched_any[i]=MagickFalse;
    effective_rights[i]=AllPolicyRights;
    resolved_rights[i]=AllPolicyRights;
  }
  /*
    Load policies.
  */
  if ((GetLogEventMask() & PolicyEvent) != 0)
    (void) LogMagickEvent(PolicyEvent,GetMagickModule(),
      "Domain: %s; name: %s; rights=%s; pattern=\"%s\"; ...",
      CommandOptionToMnemonic(MagickPolicyDomainOptions,domain),
      name == (const char *) NULL ? "undefined" : name,
      CommandOptionToMnemonic(MagickPolicyRightsOptions,rights),
      pattern == (const char *) NULL ? "undefined" : pattern);
  exception=AcquireExceptionInfo();
  status=IsPolicyCacheInstantiated(exception);
  exception=DestroyExceptionInfo(exception);
  if (status == MagickFalse)
    {
      if ((GetLogEventMask() & PolicyEvent) != 0)
        (void) LogMagickEvent(PolicyEvent,GetMagickModule(),
          "  authorized: false (security policies could not be loaded)");
      return(MagickFalse);
    }
  if (pattern == (const char *) NULL)
    {
      if ((GetLogEventMask() & PolicyEvent) != 0)
        (void) LogMagickEvent(PolicyEvent,GetMagickModule(),
          "  authorized: false (pattern is null)");
      return(MagickFalse);
    }
  /*
    Pre-provision canonical paths outside the policy semaphore lock to avoid
    blocking concurrent policy checks on filesystem I/O (realpath).
  */
  if (domain == PathPolicyDomain)
    {
      paths_provisioned=MagickTrue;
      GetPathComponent(pattern,HeadPath,directory);
      GetPathComponent(pattern,TailPath,filename);
      if ((*directory == '\0') && (LocaleCompare(pattern,"-") != 0))
        {
          /*
            No directory component: the file lives in the root directory
            (e.g. "/new") or in the current directory (e.g. "new").  Name the
            directory explicitly, otherwise a file that does not exist yet is
            never judged by where it will actually land.
          */
          GetPathComponent(pattern,CanonicalPath,given_path);
          if (IsPolicyPathSeparator(*given_path) != MagickFalse)
            (void) CopyMagickString(directory,DirectorySeparator,MagickPathExtent);
          else
            (void) CopyMagickString(directory,".",MagickPathExtent);
        }
      canonical_directory=realpath_utf8(directory);
      if ((canonical_directory != (char *) NULL) && (*filename != '\0'))
        {
          const char
            *separator = DirectorySeparator;

          size_t
            length;

          /*
            Do not double the separator when the directory is the root.
          */
          length=strlen(canonical_directory);
          if ((length != 0) &&
              (IsPolicyPathSeparator(canonical_directory[length-1]) != MagickFalse))
            separator="";
          length+=strlen(filename)+2;
          canonical_candidate=(char *) AcquireCriticalMemory(length*sizeof(*canonical_candidate));
          (void) FormatLocaleString(canonical_candidate,length,"%s%s%s",canonical_directory,
            separator,filename);
        }
      canonical_path=realpath_utf8(pattern);
      /*
        A target that does not exist yet (e.g. a file about to be written) has
        no realpath; resolve it as canonical directory plus basename instead so
        that lexical tricks such as "allowed/../denied/new" are still judged by
        where the file will actually land.
      */
      resolved_path=canonical_path != (char *) NULL ? canonical_path : canonical_candidate;
    }
  /*
    Evaluate policies in order; the last matching policy wins.  A path is evaluated twice:
    once by the name it was given (lexical, canonical directory, or canonical directory plus
    basename) and once by its fully resolved path.  Both evaluations must authorize the request,
    so a symbolic link inside an allowed directory cannot reach a target the policy denies.

    Per-user policies and policies added at runtime by SetMagickSecurityPolicy() are each evaluated
    separately (last match wins among themselves) and the results are intersected with the
    system policy, so they may restrict rights but can never grant a right the system policy denies.
  */
  LockSemaphoreInfo(policy_semaphore);
  p=GetHeadElementInLinkedList(policy_cache);
  for ( ; p != (ElementInfo *) NULL; p=p->next)
  {
    const PolicyInfo
      *policy = (PolicyInfo *) p->value;

    MagickBooleanType
      match = MagickFalse;

    PolicyOrigin
      origin;

    if ((policy->domain != domain) || (policy->pattern == (char *) NULL))
      continue;
    origin=policy->origin;
    if ((name != (char *) NULL) && ((policy->name == (char *) NULL) ||
        (LocaleCompare(name,policy->name) != 0)))
      continue;
    if (policy->domain == PathPolicyDomain)
      {
        /*
          Match the given name against the directory and basename forms.
        */
        match=IsPathPolicyMatch(pattern,policy->pattern);
        if ((canonical_directory != (char *) NULL) && (match == MagickFalse))
          match=IsPathPolicyMatch(canonical_directory,policy->pattern);
        if ((canonical_candidate != (char *) NULL) && (match == MagickFalse))
          match=IsPathPolicyMatch(canonical_candidate,policy->pattern);
        /*
          Match the fully resolved path on its own.
        */
        if ((resolved_path != (char *) NULL) &&
            (IsPathPolicyMatch(resolved_path,policy->pattern) != MagickFalse))
          {
            resolved_matched_any[origin]=MagickTrue;
            resolved_rights[origin]=policy->rights;
          }
      }
    else
      match=GlobExpression(pattern,policy->pattern,MagickFalse);
    if (match == MagickFalse)
      continue;
    matched_any[origin]=MagickTrue;
    effective_rights[origin]=policy->rights;
  }
  UnlockSemaphoreInfo(policy_semaphore);
  /*
    Is rights authorized?
  */
  status=MagickTrue;
  for (i=0; i < (ssize_t) NumberPolicyOrigins; i++)
  {
    if ((matched_any[i] != MagickFalse) &&
        (IsPolicyRightsGranted(rights,effective_rights[i]) == MagickFalse))
      status=MagickFalse;
    if ((resolved_matched_any[i] != MagickFalse) &&
        (IsPolicyRightsGranted(rights,resolved_rights[i]) == MagickFalse))
      status=MagickFalse;
  }
  /*
    A symbolic link that does not resolve (dangling or looping) has no target
    to evaluate; following it on write could create a file anywhere.
  */
  if ((paths_provisioned != MagickFalse) && (canonical_path == (char *) NULL) &&
      (is_symlink_utf8(pattern) != MagickFalse))
    {
      struct stat
        attributes;

      if (GetPathAttributes(pattern,&attributes) == MagickFalse)
        status=MagickFalse;
    }
  if (canonical_directory != (char *) NULL)
    canonical_directory=DestroyString(canonical_directory);
  if (canonical_candidate != (char *) NULL)
    canonical_candidate=DestroyString(canonical_candidate);
  if (canonical_path != (char *) NULL)
    canonical_path=DestroyString(canonical_path);
  if ((GetLogEventMask() & PolicyEvent) != 0)
    (void) LogMagickEvent(PolicyEvent,GetMagickModule(),"  authorized: %s",status == MagickFalse ?
      "false" : "true");
  return(status);
}

MagickExport MagickBooleanType IsRightsAuthorized(const PolicyDomain domain,
  const PolicyRights rights,const char *pattern)
{
  return(IsRightsAuthorizedByName(domain,(const char *) NULL,rights,pattern));
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%  L i s t P o l i c y I n f o                                                %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ListPolicyInfo() lists policies to the specified file.
%
%  The format of the ListPolicyInfo method is:
%
%      MagickBooleanType ListPolicyInfo(FILE *file,ExceptionInfo *exception)
%
%  A description of each parameter follows.
%
%    o file:  List policy names to this file handle.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport MagickBooleanType ListPolicyInfo(FILE *file,ExceptionInfo *exception)
{
  const char
    *path,
    *domain;

  const PolicyInfo
    **policy_info;

  size_t
    number_policies;

  ssize_t
    i;

  /*
    List name and attributes of each policy in the list.
  */
  if (file == (const FILE *) NULL)
    file=stdout;
  policy_info=GetPolicyInfoList("*",&number_policies,exception);
  if (policy_info == (const PolicyInfo **) NULL)
    return(MagickFalse);
  path=(const char *) NULL;
  for (i=0; i < (ssize_t) number_policies; i++)
  {
    if (policy_info[i]->stealth != MagickFalse)
      continue;
    if (((path == (const char *) NULL) || (LocaleCompare(path,policy_info[i]->path) != 0)) &&
         (policy_info[i]->path != (char *) NULL))
      (void) FormatLocaleFile(file,"\nPath: %s\n",policy_info[i]->path);
    path=policy_info[i]->path;
    domain=CommandOptionToMnemonic(MagickPolicyDomainOptions,policy_info[i]->domain);
    (void) FormatLocaleFile(file,"  Policy: %s\n",domain);
    if ((policy_info[i]->domain == CachePolicyDomain) ||
        (policy_info[i]->domain == ResourcePolicyDomain) ||
        (policy_info[i]->domain == SystemPolicyDomain))
      {
        if (policy_info[i]->name != (char *) NULL)
          (void) FormatLocaleFile(file,"    name: %s\n",policy_info[i]->name);
        if (policy_info[i]->value != (char *) NULL)
          (void) FormatLocaleFile(file,"    value: %s\n",policy_info[i]->value);
      }
    if (((policy_info[i]->domain != CachePolicyDomain) &&
         (policy_info[i]->domain != ResourcePolicyDomain) &&
         (policy_info[i]->domain != SystemPolicyDomain)) ||
        (policy_info[i]->pattern != (char *) NULL))
      {
        (void) FormatLocaleFile(file,"    rights: ");
        if (policy_info[i]->rights == NoPolicyRights)
          (void) FormatLocaleFile(file,"None ");
        if ((policy_info[i]->rights & ReadPolicyRights) != 0)
          (void) FormatLocaleFile(file,"Read ");
        if ((policy_info[i]->rights & WritePolicyRights) != 0)
          (void) FormatLocaleFile(file,"Write ");
        if ((policy_info[i]->rights & ExecutePolicyRights) != 0)
          (void) FormatLocaleFile(file,"Execute ");
        (void) FormatLocaleFile(file,"\n");
        if (policy_info[i]->pattern != (char *) NULL)
          (void) FormatLocaleFile(file,"    pattern: %s\n",policy_info[i]->pattern);
      }
  }
  policy_info=(const PolicyInfo **) RelinquishMagickMemory((void *) policy_info);
  (void) fflush(file);
  return(MagickTrue);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   L o a d P o l i c y C a c h e                                             %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  LoadPolicyCache() loads the policy configurations which provides a mapping
%  between policy attributes and a policy domain.
%
%  The format of the LoadPolicyCache method is:
%
%      MagickBooleanType LoadPolicyCache(LinkedListInfo *cache,const char *xml,
%        const char *filename,const size_t depth,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o xml:  The policy list in XML format.
%
%    o filename:  The policy list filename.
%
%    o depth: depth of <include /> statements.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static void *DestroyPolicyElement(void *policy_info)
{
  PolicyInfo
    *p;

  p=(PolicyInfo *) policy_info;
  if (p->exempt == MagickFalse)
    {
      if (p->value != (char *) NULL)
        p->value=DestroyString(p->value);
      if (p->pattern != (char *) NULL)
        p->pattern=DestroyString(p->pattern);
      if (p->name != (char *) NULL)
        p->name=DestroyString(p->name);
      if (p->path != (char *) NULL)
        p->path=DestroyString(p->path);
    }
  p=(PolicyInfo *) RelinquishMagickMemory(p);
  return((void *) NULL);
}

static MagickBooleanType LoadPolicyCache(LinkedListInfo *cache,const char *policy,
  const char *filename,const size_t depth,ExceptionInfo *exception)
{
  char
    keyword[MagickPathExtent],
    *token;

  const char
    *q;

  MagickBooleanType
    status;

  PolicyInfo
    *policy_info;

  size_t
    extent;

  /*
    Load the policy map file.
  */
  (void) LogMagickEvent(ConfigureEvent,GetMagickModule(),"Loading policy file \"%s\" ...",
    filename);
  if ((cache == (LinkedListInfo *) NULL) || (policy == (char *) NULL))
    return(MagickFalse);
  status=MagickTrue;
  policy_info=(PolicyInfo *) NULL;
  token=AcquirePolicyString(policy,MagickPathExtent);
  extent=strlen(token)+MagickPathExtent;
  for (q=policy; *q != '\0'; )
  {
    /*
      Interpret XML.
    */
    if (SkipXMLComment(&q) == MagickFalse)
      {
        (void) ThrowMagickException(exception,GetMagickModule(),ConfigureError,
          "UnterminatedComment","`%s'",filename);
        status=MagickFalse;
        break;
      }
    (void) GetNextToken(q,&q,extent,token);
    if (*token == '\0')
      {
        /*
          An empty quoted string (e.g. xmlns="") is not the end of the policies.
        */
        if (*q == '\0')
          break;
        continue;
      }
    (void) CopyMagickString(keyword,token,MagickPathExtent);
    if (LocaleNCompare(keyword,"<!DOCTYPE",9) == 0)
      {
        if (SkipXMLDocType(&q) == MagickFalse)
          {
            /*
              Detect unterminated DOCTYPE.
            */
            (void) ThrowMagickException(exception,GetMagickModule(),ConfigureError,
              "UnterminatedDOCTYPE","`%s'",filename);
            status=MagickFalse;
            break;
          }
        continue;
      }
    if (LocaleCompare(keyword,"<include") == 0)
      {
        /*
          Include element: stop at the end of the start tag, so the policies
          that follow <include file="..."></include> are not skipped.
        */
        while ((LocaleCompare(token,"/>") != 0) && (LocaleCompare(token,">") != 0) &&
               (*q != '\0'))
        {
          (void) CopyMagickString(keyword,token,MagickPathExtent);
          (void) GetNextToken(q,&q,extent,token);
          if (*token != '=')
            continue;
          (void) GetNextToken(q,&q,extent,token);
          if (LocaleCompare(keyword,"file") == 0)
            {
              if (depth >= MagickMaxRecursionDepth)
                {
                  (void) ThrowMagickException(exception,GetMagickModule(),ConfigureError,
                    "IncludeElementNestedTooDeeply","`%s'",token);
                  status=MagickFalse;
                  break;
                }
              else
                {
                  char
                    path[MagickPathExtent],
                    *file_xml;

                  GetPathComponent(filename,HeadPath,path);
                  if (*path != '\0')
                    (void) ConcatenateMagickString(path,DirectorySeparator,MagickPathExtent);
                  if (IsPolicyPathSeparator(*token) != MagickFalse)
                    (void) CopyMagickString(path,token,MagickPathExtent);
                  else
                    (void) ConcatenateMagickString(path,token,MagickPathExtent);
                  file_xml=FileToXML(path,~0UL);
                  if (file_xml == (char *) NULL)
                    {
                      /*
                        Fail closed: the file may hold rules that deny rights.
                      */
                      (void) ThrowMagickException(exception,GetMagickModule(),ConfigureError,
                        "UnableToOpenConfigureFile","`%s'",path);
                      status=MagickFalse;
                      break;
                    }
                  if (LoadPolicyCache(cache,file_xml,path,depth+1,exception) == MagickFalse)
                    status=MagickFalse;
                  file_xml=DestroyString(file_xml);
                  if (status == MagickFalse)
                    break;
                }
            }
          *token='\0';  /* an attribute value does not end the tag */
        }
        if (status == MagickFalse)
          break;
        continue;
      }
    if (LocaleCompare(keyword,"<policy") == 0)
      {
        /*
          Policy element.  Fail closed if the prior element is not closed: it
          may deny rights.
        */
        if (policy_info != (PolicyInfo *) NULL)
          break;
        policy_info=(PolicyInfo *) AcquireCriticalMemory(sizeof(*policy_info));
        (void) memset(policy_info,0,sizeof(*policy_info));
        policy_info->path=AcquirePolicyString(filename,1);
        policy_info->exempt=MagickFalse;
        policy_info->signature=MagickCoreSignature;
        continue;
      }
    if (policy_info == (PolicyInfo *) NULL)
      continue;
    if ((LocaleCompare(keyword,"/>") == 0) || (LocaleCompare(keyword,"</policy>") == 0) ||
        (LocaleCompare(keyword,"</policy") == 0))
      {
        status=AppendValueToLinkedList(cache,policy_info);
        if (status == MagickFalse)
          {
            (void) ThrowMagickException(exception,GetMagickModule(),ResourceLimitError,
              "MemoryAllocationFailed","`%s'",policy_info->name == (char *) NULL ?
              "" : policy_info->name);
            policy_info=(PolicyInfo *) DestroyPolicyElement(policy_info);
          }
        policy_info=(PolicyInfo *) NULL;
        continue;
      }
    (void) GetNextToken(q,(const char **) NULL,extent,token);
    if (*token != '=')
      continue;
    (void) GetNextToken(q,&q,extent,token);
    (void) GetNextToken(q,&q,extent,token);
    switch (*keyword)
    {
      case 'D':
      case 'd':
      {
        if (LocaleCompare((char *) keyword,"domain") == 0)
          {
            ssize_t
              parsed_domain;

            parsed_domain=ParseCommandOption(MagickPolicyDomainOptions,MagickTrue,token);
            if (parsed_domain < 0)
              {
                (void) ThrowMagickException(exception,GetMagickModule(),ConfigureError,
                  "UnrecognizedPolicyDomain","`%s'",token);
                status=MagickFalse;
              }
            else
              policy_info->domain=(PolicyDomain) parsed_domain;
            break;
          }
        break;
      }
      case 'N':
      case 'n':
      {
        if (LocaleCompare((char *) keyword,"name") == 0)
          {
            if (policy_info->name != (char *) NULL)
              policy_info->name=DestroyString(policy_info->name);
            policy_info->name=AcquirePolicyString(token,1);
            break;
          }
        break;
      }
      case 'P':
      case 'p':
      {
        if (LocaleCompare((char *) keyword,"pattern") == 0)
          {
            if (policy_info->pattern != (char *) NULL)
              policy_info->pattern=DestroyString(policy_info->pattern);
            policy_info->pattern=AcquirePolicyString(token,1);
            break;
          }
        break;
      }
      case 'R':
      case 'r':
      {
        if (LocaleCompare((char *) keyword,"rights") == 0)
          {
            ssize_t
              parsed_rights;

            parsed_rights=ParseCommandOption(MagickPolicyRightsOptions,MagickTrue,token);
            if (parsed_rights < 0)
              {
                (void) ThrowMagickException(exception,GetMagickModule(),ConfigureError,
                  "UnrecognizedPolicyRights","`%s'",token);
                status=MagickFalse;
              }
            else
              policy_info->rights=(PolicyRights) parsed_rights;
            break;
          }
        break;
      }
      case 'S':
      case 's':
      {
        if (LocaleCompare((char *) keyword,"stealth") == 0)
          {
            policy_info->stealth=IsStringTrue(token);
            break;
          }
        break;
      }
      case 'V':
      case 'v':
      {
        if (LocaleCompare((char *) keyword,"value") == 0)
          {
            if (policy_info->value != (char *) NULL)
              policy_info->value=DestroyString(policy_info->value);
            policy_info->value=AcquirePolicyString(token,1);
            break;
          }
        break;
      }
      default:
        break;
    }
    if (status == MagickFalse)
      break;
  }
  if (policy_info != (PolicyInfo *) NULL)
    {
      if (status != MagickFalse)
        {
          (void) ThrowMagickException(exception,GetMagickModule(),ConfigureError,
            "UnterminatedPolicyElement","`%s'",filename);
          status=MagickFalse;
        }
      policy_info=(PolicyInfo *) DestroyPolicyElement(policy_info);
    }
  token=(char *) RelinquishMagickMemory(token);
  return(status);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   P o l i c y C o m p o n e n t G e n e s i s                               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  PolicyComponentGenesis() instantiates the policy component.
%
%  The format of the PolicyComponentGenesis method is:
%
%      MagickBooleanType PolicyComponentGenesis(void)
%
*/
MagickPrivate MagickBooleanType PolicyComponentGenesis(void)
{
  if (policy_semaphore == (SemaphoreInfo *) NULL)
    policy_semaphore=AcquireSemaphoreInfo();
  return(MagickTrue);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   P o l i c y C o m p o n e n t T e r m i n u s                             %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  PolicyComponentTerminus() destroys the policy component.
%
%  The format of the PolicyComponentTerminus method is:
%
%      PolicyComponentTerminus(void)
%
*/
MagickPrivate void PolicyComponentTerminus(void)
{
  if (policy_semaphore == (SemaphoreInfo *) NULL)
    ActivateSemaphoreInfo(&policy_semaphore);
  LockSemaphoreInfo(policy_semaphore);
  if (policy_cache != (LinkedListInfo *) NULL)
    policy_cache=DestroyLinkedList(policy_cache,DestroyPolicyElement);
  UnlockSemaphoreInfo(policy_semaphore);
  RelinquishSemaphoreInfo(&policy_semaphore);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%  S e t M a g i c k S e c u r i t y P o l i c y                              %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  SetMagickSecurityPolicy() sets or restricts the ImageMagick security policy.
%  It returns MagickFalse if the policy does not parse.
%
%  The format of the SetMagickSecurityPolicy method is:
%
%      MagickBooleanType SetMagickSecurityPolicy(const char *policy,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o policy: the security policy in the XML format.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static MagickBooleanType ValidateSecurityPolicy(const char *policy,const char *url,
  ExceptionInfo *exception)
{
#if defined(MAGICKCORE_XML_DELEGATE)
  xmlDocPtr
    document;

  /*
    Parse security policy (disable network and entity expansion for XXE safety).
  */
  document=(xmlDocPtr) NULL;
  if (strlen(policy) <= (size_t) INT_MAX)
    document=xmlReadMemory(policy,(int) strlen(policy),url,NULL,XML_PARSE_NOERROR |
      XML_PARSE_NOWARNING | XML_PARSE_NONET);
  if (document == (xmlDocPtr) NULL)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),ConfigureError,
        "PolicyValidationException","'%s'",url);
      return(MagickFalse);
    }
  xmlFreeDoc(document);
#else
  (void) policy;
  (void) url;
  (void) exception;
#endif
  return(MagickTrue);
}

static MagickSizeType PolicyValueToLimit(const PolicyDomain domain,
  const char *name,const char *value)
{
  if (LocaleCompare(value,"unlimited") == 0)
    return(MagickResourceInfinity);
  if ((domain == ResourcePolicyDomain) && (LocaleCompare(name,"time") == 0))
    return((MagickSizeType) ParseMagickTimeToLive(value));
  if ((domain == SystemPolicyDomain) && (LocaleCompare(name,"shred") == 0))
    return((MagickSizeType) MagickMax(StringToInteger(value),0));
  return(StringToMagickSizeType(value,100.0));
}

static const char *GetPolicyValueInForce(LinkedListInfo *cache,const PolicyDomain domain,
  const char *name,const PolicyOrigin origin)
{
  const char
    *value = (const char *) NULL;

  ElementInfo
    *p;

  /*
    Return the value in force, considering only policies up to and including
    the specified origin.  Last match wins.
  */
  p=GetHeadElementInLinkedList(cache);
  for ( ; p != (ElementInfo *) NULL; p=p->next)
  {
    const PolicyInfo
      *policy = (const PolicyInfo *) p->value;

    if ((policy->origin > origin) || (policy->domain != domain) ||
        (policy->name == (char *) NULL) || (LocaleCompare(name,policy->name) != 0))
      continue;
    value=policy->value;
  }
  if ((value != (const char *) NULL) && (*value == '\0'))
    value=(const char *) NULL;
  return(value);
}

static void ClampPolicyValue(LinkedListInfo *cache,PolicyInfo *policy_info)
{
  const char
    *current;

  MagickBooleanType
    is_limit = MagickFalse,
    larger_is_stricter = MagickFalse;

  PolicyOrigin
    origin;

  /*
    A per-user or runtime policy may tighten a limit already in force, never
    loosen it.  Clamp the stored value too, because GetPolicyValue() returns
    the last matching policy and later limit updates are clamped against it.
    The caller must hold the policy semaphore.
  */
  if (policy_info->name == (char *) NULL)
    return;
  switch (policy_info->domain)
  {
    case ResourcePolicyDomain:
    {
      if (ParseCommandOption(MagickResourceOptions,MagickFalse,policy_info->name) < 0)
        break;
      is_limit=MagickTrue;
      if (LocaleCompare(policy_info->name,"throttle") == 0)
        larger_is_stricter=MagickTrue;
      break;
    }
    case SystemPolicyDomain:
    {
      if (LocaleCompare(policy_info->name,"shred") == 0)
        larger_is_stricter=MagickTrue;
      else
        if ((LocaleCompare(policy_info->name,"max-memory-request") != 0) &&
            (LocaleCompare(policy_info->name,"max-profile-count") != 0) &&
            (LocaleCompare(policy_info->name,"max-profile-size") != 0) &&
            (LocaleCompare(policy_info->name,"max-text-glyphs") != 0))
          break;
      is_limit=MagickTrue;
      break;
    }
    default:
      break;
  }
  if ((is_limit == MagickFalse) &&
      ((LocaleCompare(policy_info->name,"memory-map") == 0) ||
       (LocaleCompare(policy_info->name,"pixel-cache-memory") == 0)))
    {
      /*
        Requiring anonymous memory mapping is the one value that can only
        restrict.  Any other value has no effect except to hide a policy that
        does require it (pixel-cache-memory is a deprecated alias that takes
        precedence over cache:memory-map), so withdraw the policy.
      */
      if ((policy_info->value == (char *) NULL) ||
          (LocaleCompare(policy_info->value,"anonymous") != 0))
        policy_info->name=DestroyString(policy_info->name);
      return;
    }
  /*
    Compare a per-user policy against the system policies only, so the last
    match still wins within the user's own file.  A limit set at runtime can
    only be lowered, so compare it against everything in force.  If not a
    numeric limit (e.g. font, temporary-path, shared-secret), there is no
    stricter or looser: a value defined by a more trusted origin is not this
    policy's to replace.
  */
  origin=RuntimePolicyOrigin;
  if ((is_limit == MagickFalse) || (policy_info->origin == UserPolicyOrigin))
    origin=(PolicyOrigin) (policy_info->origin-1);
  current=GetPolicyValueInForce(cache,policy_info->domain,policy_info->name,origin);
  if (current == (const char *) NULL)
    return;
  if ((is_limit != MagickFalse) && (policy_info->value != (char *) NULL) &&
      (*policy_info->value != '\0'))
    {
      MagickSizeType
        current_limit,
        limit;

      current_limit=PolicyValueToLimit(policy_info->domain,policy_info->name,current);
      limit=PolicyValueToLimit(policy_info->domain,policy_info->name,policy_info->value);
      if (((larger_is_stricter == MagickFalse) && (limit <= current_limit)) ||
          ((larger_is_stricter != MagickFalse) && (limit >= current_limit)))
        return;
    }
  /*
    Looser, or a missing or empty value, which GetPolicyValue() would report as
    no policy at all: keep the value in force.
  */
  if (policy_info->value != (char *) NULL)
    policy_info->value=DestroyString(policy_info->value);
  policy_info->value=AcquirePolicyString(current,1);
}

MagickExport MagickBooleanType SetMagickSecurityPolicy(const char *policy,
  ExceptionInfo *exception)
{
  MagickBooleanType
    status;

  LinkedListInfo
    *user_policies;

  PolicyInfo
    *p;

  /*
    Load user policies.
  */
  assert(exception != (ExceptionInfo *) NULL);
  if (policy == (const char *) NULL)
    return(MagickFalse);
  if (ValidateSecurityPolicy(policy,PolicyFilename,exception) == MagickFalse)
    return(MagickFalse);
  if (IsPolicyCacheInstantiated(exception) == MagickFalse)
    return(MagickFalse);
  /*
    Parse user policies exactly once (an <include/> file is read a single time,
    so it cannot change between validation and commit).
  */
  user_policies=NewLinkedList(0);
  if (user_policies == (LinkedListInfo *) NULL)
    return(MagickFalse);
  status=LoadPolicyCache(user_policies,policy,"[user-policy]",0,exception);
  if (status == MagickFalse)
    {
      user_policies=DestroyLinkedList(user_policies,DestroyPolicyElement);
      return(MagickFalse);
    }
  /*
    Synchronize values before committing, so limits are clamped against the
    policies already in force (policy.xml) rather than against the user
    values themselves; a user policy may restrict a limit but not raise it.
  */
  ResetLinkedListIterator(user_policies);
  p=(PolicyInfo *) GetNextValueInLinkedList(user_policies);
  while (p != (PolicyInfo *) NULL)
  {
    p->origin=RuntimePolicyOrigin;
    LockSemaphoreInfo(policy_semaphore);
    ClampPolicyValue(policy_cache,p);
    UnlockSemaphoreInfo(policy_semaphore);
    if ((p->name != (char *) NULL) && (p->value != (char *) NULL))
      (void) SetMagickSecurityPolicyValue(p->domain,p->name,p->value,exception);
    p=(PolicyInfo *) GetNextValueInLinkedList(user_policies);
  }
  /*
    Commit the parsed policies to the live cache in order, under one lock.
  */
  LockSemaphoreInfo(policy_semaphore);
  p=(PolicyInfo *) RemoveElementFromLinkedList(user_policies,0);
  while (p != (PolicyInfo *) NULL)
  {
    if (AppendValueToLinkedList(policy_cache,p) == MagickFalse)
      {
        (void) ThrowMagickException(exception,GetMagickModule(),ResourceLimitError,
          "MemoryAllocationFailed","`%s'",p->name == (char *) NULL ? "" : p->name);
        (void) DestroyPolicyElement(p);
        status=MagickFalse;
      }
    p=(PolicyInfo *) RemoveElementFromLinkedList(user_policies,0);
  }
  UnlockSemaphoreInfo(policy_semaphore);
  user_policies=DestroyLinkedList(user_policies,DestroyPolicyElement);
  return(status);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%  S e t M a g i c k S e c u r i t y P o l i c y V a l u e                    %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  SetMagickSecurityPolicyValue() sets a value associated with an ImageMagick
%  security policy.  For most policies, the value must be less than any value
%  set by the security policy configuration file (i.e. policy.xml).  It returns
%  MagickFalse if the policy cannot be modified or if the policy does not parse.
%
%  The format of the SetMagickSecurityPolicyValue method is:
%
%      MagickBooleanType SetMagickSecurityPolicyValue(
%        const PolicyDomain domain,const char *name,const char *value,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o domain: the domain of the policy (e.g. system, resource).
%
%    o name: the name of the policy.
%
%    o value: the value to set the policy to.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport MagickBooleanType SetMagickSecurityPolicyValue(const PolicyDomain domain,
  const char *name,const char *value,ExceptionInfo *exception)
{
  magick_unreferenced(exception);
  assert(exception != (ExceptionInfo *) NULL);
  if ((name == (const char *) NULL) || (value == (const char *) NULL))
    return(MagickFalse);
  switch (domain)
  {
    case CachePolicyDomain:
    {
      if (LocaleCompare(name,"memory-map") == 0)
        {
          if (LocaleCompare(value,"anonymous") != 0)
            return(MagickFalse);
          ResetCacheAnonymousMemory();
          ResetStreamAnonymousMemory();
          return(MagickTrue);
        }
      break;
    }
    case ResourcePolicyDomain:
    {
      ssize_t
        type;

      type=ParseCommandOption(MagickResourceOptions,MagickFalse,name);
      if (type >= 0)
        {
          MagickSizeType
            limit;

          limit=MagickResourceInfinity;
          if (LocaleCompare("unlimited",value) != 0)
            limit=StringToMagickSizeType(value,100.0);
          if (((ResourceType) type == TimeResource) && (LocaleCompare("unlimited",value) != 0))
            limit=(MagickSizeType) ParseMagickTimeToLive(value);
          return(SetMagickResourceLimit((ResourceType) type,limit));
        }
      break;
    }
    case SystemPolicyDomain:
    {
      if (LocaleCompare(name,"max-memory-request") == 0)
        {
          MagickSizeType
            limit;

          limit=MagickResourceInfinity;
          if (LocaleCompare("unlimited",value) != 0)
            limit=StringToMagickSizeType(value,100.0);
          SetMaxMemoryRequest(limit);
          return(MagickTrue);
        }
      if (LocaleCompare(name,"max-profile-size") == 0)
        {
          MagickSizeType
            limit;

          limit=MagickResourceInfinity;
          if (LocaleCompare("unlimited",value) != 0)
            limit=StringToMagickSizeType(value,100.0);
          SetMaxProfileSize(limit);
          return(MagickTrue);
        }
      if (LocaleCompare(name,"memory-map") == 0)
        {
          if (LocaleCompare(value,"anonymous") != 0)
            return(MagickFalse);
          ResetVirtualAnonymousMemory();
          return(MagickTrue);
        }
      if (LocaleCompare(name,"precision") == 0)
        {
          int
            limit;

          limit=StringToInteger(value);
          SetMagickPrecision(limit);
          return(MagickTrue);
        }
      break;
    }
    case CoderPolicyDomain:
    case DelegatePolicyDomain:
    case FilterPolicyDomain:
    case ModulePolicyDomain:
    case PathPolicyDomain:
    default:
      break;
  }
  return(MagickFalse);
}
