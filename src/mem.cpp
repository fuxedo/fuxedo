// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <xatmi.h>
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <vector>

#include "callinfo.h"
#include "tpmem.h"
#include "compat.h"
#include "fbfr32.h"
#include "errors.h"
#include "impexp.h"
#include "misc.h"
#include "fbfr16.h"
#include "view32.h"

namespace fux::mem {

struct tptype {
  char type[16];
  char subtype[16];
  int default_size;
  void (*init)(void *mem, size_t size);
  void (*reinit)(void *mem, size_t size);
  void (*finit)(void *mem);
  size_t (*used)(void *mem);
  // byte-order fixup for a buffer imported from a peer of the other
  // endianness; nullptr when the type carries no host-order fields
  void (*to_host)(void *mem);
};

void fml32tohost(void *mem) {
  reinterpret_cast<Fbfr32 *>(mem)->to_host();
}

size_t strused(void *ptr) { return strlen(reinterpret_cast<char *>(ptr)) + 1; }

static tptype _tptypes[] = {
    tptype{"TPINIT", "*", TPINITNEED(0), nullptr, nullptr, nullptr, nullptr,
           nullptr},
    tptype{"CARRAY", "*", 0, nullptr, nullptr, nullptr, nullptr, nullptr},
    tptype{"STRING", "*", 512, nullptr, nullptr, nullptr, strused, nullptr},
    tptype{"FML32", "*", 1024, fml32init, fml32reinit, fml32finit, fml32used,
           fml32tohost},
    tptype{"FML", "*", 1024, fml16init, fml16reinit, nullptr, fml16used,
           fml16tohost},
    tptype{"VIEW", "*", 1024, nullptr, nullptr, nullptr, view16used, nullptr},
    tptype{"VIEW32", "*", 1024, nullptr, nullptr, nullptr, view32used,
           nullptr},
    tptype{"X_OCTET", "*", 0, nullptr, nullptr, nullptr, nullptr, nullptr},
    tptype{"X_COMMON", "*", 1024, nullptr, nullptr, nullptr, view16used, nullptr},
    tptype{"XML", "*", 0, nullptr, nullptr, nullptr, strused, nullptr}};

static tpmem *memptr(char *ptr) {
  return (tpmem *)(ptr - offsetof(struct tpmem, data));
}

static const tptype *typeptr(const char *type, const char *subtype) {
  auto matches = [&](const auto &t) {
    if (strncmp(t.type, type, sizeof(t.type)) != 0) {
      return false;
    }
    // the "*" entry is the wildcard for runtime-resolved subtypes
    // (VIEW buffers resolve the name through the view registry)
    return subtype == nullptr || subtype[0] == '\0' ||
           strncmp(t.subtype, "*", sizeof(t.subtype)) == 0 ||
           strncmp(t.subtype, subtype, sizeof(t.subtype)) == 0;
  };
  const auto &tptype = std::find_if(std::cbegin(_tptypes), std::cend(_tptypes),
                                    matches);
  if (tptype == std::end(_tptypes)) {
    TPERROR(TPENOENT, "unknown type [%s] and subtype[%s]", type,
            subtype == nullptr ? "" : subtype);
    return nullptr;
  }
  return &(*tptype);
}

char *tpalloc(char *type, char *subtype, long size) {
  if (type == nullptr) {
    TPERROR(TPEINVAL, "type is nullptr");
    return nullptr;
  }

  const auto tptype = typeptr(type, subtype);
  if (tptype == nullptr) {
    return nullptr;
  }

  // view-backed buffers (VIEW/VIEW32/X_COMMON) size against the view
  // definition and must fit the allocation; both an unknown view name
  // and a view larger than the request fail with TPEOS, pinned on
  // Oracle 12.2.2
  const bool viewtyped =
      strncmp(tptype->type, "VIEW", sizeof(tptype->type)) == 0 ||
      strncmp(tptype->type, "X_COM", 5) == 0;
  long vsize = 0;
  if (viewtyped && subtype != nullptr && subtype[0] != '\0') {
    vsize = tptype->used == view32used
                ? fux::view::view32_used(subtype, 0)
                : fux::view::view_used(subtype, 0);
    if (vsize == 0) {
      TPERROR(TPEOS, "unknown VIEW %s", subtype);
      return nullptr;
    }
  }

  size = size >= tptype->default_size ? size : tptype->default_size;
  if (viewtyped && vsize > size) {
    TPERROR(TPEOS, "VIEW %s does not fit", subtype);
    return nullptr;
  }
  // types without a default size (CARRAY, X_OCTET, XML) require an
  // explicit length, like the platform
  if (size == 0) {
    TPERROR(TPEINVAL, "size must be specified for %.8s", tptype->type);
    return nullptr;
  }
  auto mem = (tpmem *)malloc(sizeof(tpmem) + size);
  // the pragma guard covers only the pragmas: on gcc < 8 the warning
  // (and the flag) do not exist, but the copies below always run
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 8
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstringop-truncation"
#endif
  strncpy(mem->type, type, sizeof(mem->type));
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 8
#pragma GCC diagnostic pop
#endif
  if (subtype != nullptr) {
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 8
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstringop-truncation"
#endif
    strncpy(mem->subtype, subtype, sizeof(mem->subtype));
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 8
#pragma GCC diagnostic pop
#endif
  } else {
    mem->subtype[0] = '\0';
  }
  mem->size = size;
  mem->owner = nullptr;
  if (tptype->init != nullptr) {
    tptype->init(mem->data, size);
  }

  // the platform leaves tperrno untouched on tpalloc success (probed
  // on 12.2); only the tptypes/tpfree/tpexport/tpimport/tprealloc
  // family resets it
  return mem->data;
}

char *tprealloc(char *ptr, long size) {
  if (ptr == nullptr) {
    TPERROR(TPEINVAL, "ptr is nullptr");
    return nullptr;
  }

  auto mem = memptr(ptr);
  const auto tptype = typeptr(mem->type, mem->subtype);
  if (tptype == nullptr) {
    return nullptr;
  }

  size = (size >= tptype->default_size) ? size : tptype->default_size;
  mem = (tpmem *)realloc(mem, sizeof(tpmem) + size);
  mem->size = size;
  if (tptype->reinit != nullptr) {
    tptype->reinit(mem->data, size);
  }

  if (mem->owner != nullptr && *(mem->owner) == ptr) {
    *(mem->owner) = mem->data;
  }
  fux::callinfo::move(ptr, mem->data);
  fux::atmi::reset_tperrno();
  return mem->data;
}
void tpfree(char *ptr) {
  if (ptr != nullptr) {
    // Inside service routines do not free buffer passed into a service routine
    auto mem = memptr(ptr);
    const auto tptype = typeptr(mem->type, mem->subtype);
    if (tptype == nullptr) {
      return;
    }
    if (tptype->finit != nullptr) {
      tptype->finit(ptr);
    }
    if (mem->owner != nullptr && *(mem->owner) == ptr) {
      *(mem->owner) = nullptr;
    }
    fux::callinfo::erase(ptr);
    free(mem);
  }
  fux::atmi::reset_tperrno();
}

long tptypes(char *ptr, char *type, char *subtype) {
  if (ptr == nullptr) {
    TPERROR(TPEINVAL, "ptr is nullptr");
    return -1;
  }

  auto mem = memptr(ptr);
  const auto tptype = typeptr(mem->type, mem->subtype);
  if (tptype == nullptr) {
    TPERROR(TPEINVAL, "Buffer not fielded");
    return -1;
  }
  // the platform's type names are at most 8 characters (X_COMMON);
  // callers size their buffers for 8, so that is what is handed back
  if (type != nullptr) {
    std::copy_n(mem->type, 8, type);
  }
  if (subtype != nullptr) {
    std::copy_n(mem->subtype, sizeof(mem->subtype), subtype);
  }

  fux::atmi::reset_tperrno();
  return mem->size;
}

int tpimport(char *istr, long ilen, char **obuf, long *olen, long flags) {
  if (istr == nullptr) {
    TPERROR(TPEINVAL, "istr is NULL");
    return -1;
  }
  if (obuf == nullptr) {
    TPERROR(TPEINVAL, "obuf is NULL");
    return -1;
  }
  if (!fux::compat::is221 && (flags & ~TPEX_STRING) != 0) {
    // 12.x rejects unknown flag bits; 22.x accepts and ignores them
    TPERROR(TPEINVAL, "Invalid flags");
    return -1;
  }

  if (ilen == 0) {
    flags |= TPEX_STRING;
  }

  if (fux::impexp::looks_like_der(
          istr, (flags & TPEX_STRING) ? static_cast<long>(strlen(istr)) : ilen,
          (flags & TPEX_STRING) != 0)) {
    bool narrow = !(fux::compat::is221 && (flags & TPEX_XDR64LONG));
    // a legacy CARRAY image can also start with 0x30: when the DER
    // parse fails, fall through to the legacy reader instead of
    // failing the import
    if (fux::impexp::import_buffer(istr, ilen, obuf, olen,
                                   (flags & TPEX_STRING) != 0, narrow,
                                   fux::compat::is221) == 1) {
      return 1;
    }
  }

  long needed = sizeof(tpmem);
  if (flags & TPEX_STRING) {
    ilen = strlen(istr);
    if (ilen % 4) {
      // 12.x reports TPEPROTO, 22.x reports TPESYSTEM for malformed input
      if (fux::compat::is221) {
        TPERROR(TPESYSTEM, "Invalid base64 string");
      } else {
        TPERROR(TPEPROTO, "Invalid base64 string");
      }
      return -1;
    }
    needed += ilen / 4 * 3;
  } else {
    needed += ilen;
  }

  if (*obuf == nullptr) {
    // a NULL target means the caller wants the library to allocate
    // (tpalloc by the wire type; freed with tpfree()). Pinned on a
    // booted 12.2.2 domain: NULL allocates, a caller-supplied
    // non-tpalloc'd buffer is rejected
    constexpr auto prefix = offsetof(tpmem, type);
    char type[sizeof(tpmem::type) + 1] = {};
    char subtype[sizeof(tpmem::subtype) + 1] = {};
    char wire[sizeof(tpmem::type) + sizeof(tpmem::subtype)] = {};
    if (flags & TPEX_STRING) {
      constexpr auto wire_b64 = base64chars(sizeof(wire));
      if (ilen < static_cast<long>(wire_b64)) {
        TPERROR(TPESYSTEM, "Import buffer too small for a buffer header");
        return -1;
      }
      // base64 works in 3-byte groups, so the decoded image of the
      // fixed-size wire header can exceed the header itself (32 bytes
      // decode from 44 chars into 33); stage through a padded buffer
      char decoded[(wire_b64 / 4) * 3];
      base64decode(istr, wire_b64, decoded, sizeof(decoded));
      std::copy_n(decoded, sizeof(wire), wire);
    } else {
      if (ilen < static_cast<long>(prefix)) {
        TPERROR(TPESYSTEM, "Import buffer too small for a buffer header");
        return -1;
      }
      std::copy_n(istr, prefix, wire);
    }
    // the wire format starts at tpmem::type
    std::copy_n(wire, sizeof(tpmem::type), type);
    std::copy_n(wire + sizeof(tpmem::type), sizeof(tpmem::subtype), subtype);
    *obuf = tpalloc(type, subtype, needed - prefix);
    if (*obuf == nullptr) {
      return -1;
    }
  }

  auto omem = memptr(*obuf);
  if (needed > omem->size) {
    *obuf = tprealloc(*obuf, needed);
    omem = memptr(*obuf);
  }

  if (flags & TPEX_STRING) {
    (void)base64decode(istr, ilen,
                       reinterpret_cast<char *>(omem) + offsetof(tpmem, type),
                       ilen);
  } else {
    std::copy_n(istr, ilen,
                reinterpret_cast<char *>(omem) + offsetof(tpmem, type));
  }

  const auto tptype = typeptr(omem->type, omem->subtype);
  if (tptype == nullptr) {
    // the platform answers TPESYSTEM for a malformed wire image, not
    // the TPENOENT the unknown-type lookup reports
    TPERROR(TPESYSTEM, "Malformed import buffer");
    return -1;
  }
  if (tptype->reinit != nullptr) {
    tptype->reinit(omem->data, omem->size);
  }
  if (tptype->to_host != nullptr) {
    // a peer of the other byte order exports its buffers in its own
    // order; the receiver converts (the buffer magic says which)
    tptype->to_host(omem->data);
  }

  if (olen != nullptr) {
    *olen = ilen;
  }
  fux::atmi::reset_tperrno();
  return 1;
}

namespace {

// The machine-independent encoding narrows FLD_LONG to 32 bits (see
// fml32narrow32); applied to a staged copy, never the caller's buffer.
// 12.x fails values outside [-2^31, 2^32-1] and sign-extends on read;
// 22.x truncates silently and zero-extends (pinned on 12.2.2/22.1.1).
int narrow_image(const char *type, char *data, bool zero_extend) {
  if (strncmp(type, "FML32", sizeof(((tpmem *)nullptr)->type)) == 0) {
    return fml32narrow32(reinterpret_cast<Fbfr32 *>(data), zero_extend);
  }
  if (strncmp(type, "FML", sizeof(((tpmem *)nullptr)->type)) == 0) {
    return fml16narrow32(data, zero_extend);
  }
  return 1;
}

int export_common(char *ibuf, long ilen, char *ostr, long *olen, long flags,
                  bool narrow) {
  if (ibuf == nullptr || ostr == nullptr || olen == nullptr) {
    TPERROR(TPEINVAL, "Invalid arguments");
    return -1;
  }

  auto mem = memptr(ibuf);
  if (typeptr(mem->type, mem->subtype) == nullptr) {
    // not a tpalloc'd typed buffer (e.g. a raw Falloc32 image):
    // without the bookkeeping header the size below reads wild memory
    TPERROR(TPEINVAL, "Buffer not fielded");
    return -1;
  }
  long used = fux::mem::bufsize(ibuf, ilen);
  if (used == -1) {
    return -1;
  }

  long needed;
  if (flags & TPEX_STRING) {
    needed = base64chars(used) + 1;
  } else {
    needed = used;
  }

  if (*olen < needed) {
    TPERROR(TPELIMIT, "Output buffer too small");
    *olen = needed;
    return -1;
  }

  const char *image = reinterpret_cast<char *>(mem) + offsetof(tpmem, type);
  if (flags & TPEX_STRING) {
    std::vector<char> stage(used);
    std::copy_n(image, used, stage.data());
    if (narrow &&
        narrow_image(mem->type, stage.data() + fux::mem::headersize(),
                     fux::compat::is221) == -1) {
      TPERROR(TPESYSTEM, "FLD_LONG value does not fit 32 bits");
      return -1;
    }
    auto n = base64encode(stage.data(), used, ostr, *olen);
    ostr[n] = '\0';
  } else {
    std::copy_n(image, used, ostr);
    if (narrow &&
        narrow_image(mem->type, ostr + fux::mem::headersize(),
                     fux::compat::is221) == -1) {
      TPERROR(TPESYSTEM, "FLD_LONG value does not fit 32 bits");
      return -1;
    }
  }

  *olen = needed;
  fux::atmi::reset_tperrno();
  return 1;
}

}  // namespace

int tpexport(char *ibuf, long ilen, char *ostr, long *olen, long flags) {
  if (!fux::compat::is221 && (flags & ~TPEX_STRING) != 0) {
    // 12.x rejects unknown flag bits (including 22.x-only TPEX_XDR64LONG);
    // 22.x accepts and ignores them
    TPERROR(TPEINVAL, "Invalid flags");
    return -1;
  }
  // 22.x's TPEX_XDR64LONG opts out of the 32-bit long encoding
  bool narrow = !(fux::compat::is221 && (flags & TPEX_XDR64LONG));
  if (ibuf != nullptr && ostr != nullptr && olen != nullptr) {
    auto mem = memptr(ibuf);
    if (fux::impexp::der_type(mem->type)) {
      return fux::impexp::export_buffer(ibuf, ilen, ostr, olen, flags, narrow,
                                        fux::compat::is221);
    }
  }
  return export_common(ibuf, ilen, ostr, olen, flags, narrow);
}

int tpexport_raw(char *ibuf, long ilen, char *ostr, long *olen, long flags) {
  return export_common(ibuf, ilen, ostr, olen, flags, false);
}

void setowner(char *ptr, char **owner) { memptr(ptr)->owner = owner; }

long headersize() { return sizeof(tpmem) - offsetof(tpmem, type); }

long allocsize(char *ptr) {
  auto mem = memptr(ptr);
  return mem->size - offsetof(tpmem, type);
}

bool is_fielded(char *ptr, const char *type, bool flavor16) {
  if (ptr == nullptr || (reinterpret_cast<intptr_t>(ptr) & 7) != 0) {
    return false;
  }
  auto mem = memptr(ptr);
  if (typeptr(mem->type, mem->subtype) != nullptr) {
    // a tpalloc'd buffer: the bookkeeping header knows the type
    return strncmp(mem->type, type, 8) == 0;
  }
  // no tpalloc header (Falloc32/Falloc, foreign allocators): fall back
  // to the fielded buffer's own header plausibility - a live buffer
  // has a sane capacity and used length
  if (flavor16) {
    auto f = reinterpret_cast<const uint16_t *>(ptr);
    return f[0] > 0 && f[1] <= f[0];
  }
  auto f = reinterpret_cast<const uint32_t *>(ptr);
  return f[0] > 0 && f[0] < 0x7fffffff && f[1] <= f[0];
}

long bufsize(char *ptr, long used) {
  auto mem = memptr(ptr);
  const auto tptype = typeptr(mem->type, mem->subtype);
  if (tptype == nullptr) {
    return -1;
  }
  if (tptype->used != nullptr) {
    return tptype->used(mem->data) + sizeof(*mem) - offsetof(tpmem, type);
  } else if (used != -1) {
    return used + sizeof(*mem) - offsetof(tpmem, type);
  } else {
    return mem->size - offsetof(tpmem, type);
  }
}

}  // namespace fux::mem

char *tpalloc(char *type, char *subtype, long size) {
  return fux::atmi::exception_boundary(
      [&] { return fux::mem::tpalloc(type, subtype, size); }, nullptr);
}

char *tprealloc(char *ptr, long size) {
  return fux::atmi::exception_boundary(
      [&] { return fux::mem::tprealloc(ptr, size); }, nullptr);
}

void tpfree(char *ptr) {
  fux::atmi::exception_boundary([&] { fux::mem::tpfree(ptr); });
}

long tptypes(char *ptr, char *type, char *subtype) {
  return fux::atmi::exception_boundary(
      [&] { return fux::mem::tptypes(ptr, type, subtype); }, -1);
}

int tpimport(char *istr, long ilen, char **obuf, long *olen, long flags) {
  return fux::atmi::exception_boundary(
      [&] { return fux::mem::tpimport(istr, ilen, obuf, olen, flags); }, -1);
}
int tpexport(char *ibuf, long ilen, char *ostr, long *olen, long flags) {
  return fux::atmi::exception_boundary(
      [&] { return fux::mem::tpexport(ibuf, ilen, ostr, olen, flags); }, -1);
}
