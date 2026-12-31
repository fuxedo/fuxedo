// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "config.h"
#include "errors.h"
#include "fbfr32.h"
#include "fbfr32fld.h"

namespace fux {
namespace fml32 {

static thread_local int Ferror32_ = 0;
// Ftypcvt32() scratch, owned per thread like the error storage above.
// A pointer, not the object: this toolchain's thread_local runs no
// constructors, and a zero-initialized pointer reads as "not built yet"
static thread_local std::string *ftypcvt_toval;

static thread_local char Flasterr32_[1024] = {0};

void set_Ferror32(int err, const char *fmt, ...) {
  Ferror32_ = err;
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(Flasterr32_, sizeof(Flasterr32_), fmt, ap);
  va_end(ap);
  FUXEDO_DETAILED_FSTRERROR32(Flasterr32_);
}

void reset_Ferror32() {
  Ferror32_ = 0;
  Flasterr32_[0] = '\0';
}
}  // namespace fml32
}  // namespace fux

int *_tls_Ferror32() { return &fux::fml32::Ferror32_; }

// ABI aliases for code compiled against the platform's fml32.h, which
// reaches the error word through these accessors
extern "C" int *_Fget_Ferror_addr32(void) { return _tls_Ferror32(); }
extern "C" void setFerror32(int err) { *_tls_Ferror32() = err; }

static const char *Fstrerror32_(int err) {
#define FML32_ERROR(code, text) "LIBFML_CAT:" #code ": ERROR: " text
  switch (err) {
    case FALIGNERR:
      return FML32_ERROR(1, "Fielded buffer not aligned");
    case FNOTFLD:
      return FML32_ERROR(2, "Buffer not fielded");
    case FNOSPACE:
      return FML32_ERROR(3, "No space in fielded buffer");
    case FNOTPRES:
      return FML32_ERROR(4, "Field not present");
    case FBADFLD:
      return FML32_ERROR(5, "Unknown field number or type");
    case FTYPERR:
      return FML32_ERROR(6, "Invalid field type");
    case FEUNIX:
      return FML32_ERROR(7, "UNIX system call error");
    case FBADNAME:
      return FML32_ERROR(8, "Unknown field name");
    case FMALLOC:
      return FML32_ERROR(9, "Memory allocation failed");
    case FSYNTAX:
      return FML32_ERROR(10, "Bad syntax in boolean expression");
    case FFTOPEN:
      return FML32_ERROR(11, "Cannot find or open field table");
    case FFTSYNTAX:
      return "LIBFML_CAT:12: ";
    case FEINVAL:
      return FML32_ERROR(13, "Invalid argument to function");
    case FBADTBL:
      return FML32_ERROR(14, "Destructive concurrent access to field table");
    case FBADVIEW:
      return FML32_ERROR(15, "Cannot find or get view");
    case FVFSYNTAX:
      return FML32_ERROR(16, "Syntax error in viewfile");
    case FVFOPEN:
      return FML32_ERROR(17, "Cannot find or open viewfile");
    case FBADACM:
      return FML32_ERROR(18, "ACM contains negative value");
    case FNOCNAME:
      return FML32_ERROR(19, "Cname not found");
    case FEBADOP:
      return FML32_ERROR(20, "Invalid field type");
    case FNOTRECORD:
      return FML32_ERROR(21, "Invalid record type");
    case FRFSYNTAX:
      return FML32_ERROR(22, "Syntax error in recordfile");
    case FRFOPEN:
      return FML32_ERROR(23, "Cannot find or open recordfile");
    case FBADRECORD:
      return FML32_ERROR(24, "Cannot find or get record");
    default:
      return "";
  }
#undef FML32_ERROR
}

char *Fstrerror32(int err) { return const_cast<char *>(Fstrerror32_(err)); }

FLDID32 Fmkfldid32(int type, FLDID32 num) {
  // pinned on 12.2.2: unlike most FML calls this one leaves a prior
  // Ferror32 alone on success; numbers outside the 25-bit field-number
  // space answer BADFLDID + FBADFLD. Test the signed view too because num
  // is unsigned at the ABI.
  if (static_cast<int32_t>(num) < 1 || num > 0x1ffffff) {
    Ferror32 = FBADFLD;
    return BADFLDID;
  }
  return Fbfr32fields::Fmkfldid32(type, num);
}

int Fldtype32(FLDID32 fieldid) {
  return fux::fml32::exception_boundary(
      [&] { return Fbfr32fields::Fldtype32(fieldid); }, -1);
}

long Fldno32(FLDID32 fieldid) {
  return fux::fml32::exception_boundary(
      [&] { return Fbfr32fields::Fldno32(fieldid); }, -1);
}

static Fbfr32fields Fbfr32fields_;
// the 16-bit flavor backs Fldid()/Fname(): the platform resolves those
// through FLDTBLDIR/FIELDTBLS even when the 32-bit pair is also set
static Fbfr32fields Fbfr16fields_(true);

char *Fname32(FLDID32 fieldid) {
  return fux::fml32::exception_boundary(
      [&] { return Fbfr32fields_.name(fieldid); }, nullptr);
}

FLDID32 Fldid32(char *name) {
  return fux::fml32::exception_boundary(
      [&] { return Fbfr32fields_.fldid(name); }, BADFLDID);
}

const char *fux_fml16_field_name(FLDID32 fieldid) {
  return fux::fml32::exception_boundary(
      [&] { return Fbfr16fields_.name(fieldid); }, nullptr);
}

FLDID32 fux_fml16_field_id(const char *name) {
  return fux::fml32::exception_boundary(
      [&] { return Fbfr16fields_.fldid(name); }, BADFLDID);
}

char *Ftype32(FLDID32 fieldid) {
  // pinned on 12.2.2: the known field types answer with their name,
  // reserved (7, 8) and unassigned types fail FTYPERR, and success
  // leaves Ferror32 untouched (unlike most FML calls) - so the raw
  // type extraction, not the public Fldtype32 with its Ferror reset
  static char *const names[] = {const_cast<char *>("short"),
                                const_cast<char *>("long"),
                                const_cast<char *>("char"),
                                const_cast<char *>("float"),
                                const_cast<char *>("double"),
                                const_cast<char *>("string"),
                                const_cast<char *>("carray")};
  auto type = fux_fldtype32(fieldid);
  if (type >= FLD_SHORT && type <= FLD_CARRAY) {
    return names[type];
  }
  if (type >= FLD_PTR && type <= FLD_MBSTRING) {
    static char *const names32[] = {const_cast<char *>("ptr"),
                                    const_cast<char *>("fml32"),
                                    const_cast<char *>("view32"),
                                    const_cast<char *>("mbstring")};
    return names32[type - FLD_PTR];
  }
  Ferror32 = FTYPERR;
  return nullptr;
}

void F_error32(char *msg) {
  if (Ferror32 == 0) {
    return;
  }
  if (msg != nullptr) {
    fprintf(stderr, "%s: %s\n", msg, Fstrerror32(Ferror32));
  } else {
    fprintf(stderr, "%s\n", Fstrerror32(Ferror32));
  }
}

void Fidnm_unload32() {
  return fux::fml32::exception_boundary(
      [&] { return Fbfr32fields_.idnm_unload(); });
}

void Fnmid_unload32() {
  return fux::fml32::exception_boundary(
      [&] { return Fbfr32fields_.nmid_unload(); });
}

////////////////////////////////////////////////////////////////////////////

long Fneeded32(FLDOCC32 F, FLDLEN32 V) {
  return fux::fml32::exception_boundary([&] { return Fbfr32::needed(F, V); },
                                        -1);
}

FBFR32 *Falloc32(FLDOCC32 F, FLDLEN32 V) {
  fux::fml32::reset_Ferror32();
  if (V == 0) {
    // the platform rejects a zero extra-space argument with FEINVAL
    // (probed on 12.2.2); F can be 0
    FERROR(FEINVAL, "V is 0");
    return nullptr;
  }
  long buflen = Fneeded32(F, V);
  FBFR32 *fbfr = (FBFR32 *)malloc(buflen);
  Finit32(fbfr, buflen);
  return fbfr;
}

// the platform pins FALIGNERR for a null buffer (probed on 12.2)
#define FBFR32_CHECK(err, fbfr)                              \
  do {                                                       \
    if (fbfr == nullptr) {                                   \
      FERROR(FALIGNERR, "fbfr is NULL");                     \
      return err;                                            \
    }                                                        \
    if ((reinterpret_cast<intptr_t>(fbfr) & (4 - 1)) != 0) { \
      FERROR(FNOTFLD, "fbfr is aligned");                    \
      return err;                                            \
    }                                                        \
  } while (false)

#define FLDID32_CHECK(err, fldid)                                           \
  do {                                                                      \
    if ((fldid) == 0) {                                                     \
      FERROR(FBADFLD, "fldid is 0");                                        \
      return err;                                                           \
    }                                                                       \
    if (!Fbfr32fields::valid_fldtype32(Fbfr32fields::Fldtype32(fieldid))) { \
      FERROR(FTYPERR, "fldid of unknown type");                             \
      return err;                                                           \
    }                                                                       \
    if (fldid == BADFLDID) {                                                \
      FERROR(FBADFLD, "fldid is BADFLDID");                                 \
      return err;                                                           \
    }                                                                       \
  } while (false)

int Finit32(FBFR32 *fbfr, FLDLEN32 buflen) {
  FBFR32_CHECK(-1, fbfr);
  if (buflen < Fneeded32(0, 0)) {
    FERROR(FNOSPACE, "%d is less than minimum requirement", buflen);
    return -1;
  }
  return fux::fml32::exception_boundary([&] { return fbfr->init(buflen); }, -1);
}

FBFR32 *Frealloc32(FBFR32 *fbfr, FLDOCC32 F, FLDLEN32 V) {
  FBFR32_CHECK(nullptr, fbfr);

  if (F == 0 || V == 0) {
    FERROR(FEINVAL, "Invalid arguments %d %d", F, V);
    return nullptr;
  }

  long buflen = Fneeded32(F, V);
  if (buflen < Fused32(fbfr)) {
    FERROR(FNOSPACE, "%ld is less than current size", buflen);
    return nullptr;
  }

  fux::fml32::reset_Ferror32();
  fbfr = (FBFR32 *)realloc(fbfr, buflen);
  fbfr->reinit(buflen);
  return fbfr;
}

int Ffree32(FBFR32 *fbfr) {
  FBFR32_CHECK(-1, fbfr);
  fux::fml32::reset_Ferror32();
  free(fbfr);
  return 0;
}

long Fsizeof32(FBFR32 *fbfr) {
  FBFR32_CHECK(-1, fbfr);
  return fux::fml32::exception_boundary([&] { return fbfr->size(); }, -1);
}

// pinned on Oracle 22.1: 1 for a live FML32 buffer, 0 for other buffer
// types and non-buffers; a predicate, never touches Ferror
int Fielded32(FBFR32 *fbfr) {
  return fux::mem::is_fielded(reinterpret_cast<char *>(fbfr), "FML32") ? 1 : 0;
}

long Fused32(FBFR32 *fbfr) {
  FBFR32_CHECK(-1, fbfr);
  return fux::fml32::exception_boundary([&] { return fbfr->used(); }, -1);
}

long Funused32(FBFR32 *fbfr) {
  FBFR32_CHECK(-1, fbfr);
  return fux::fml32::exception_boundary([&] { return fbfr->unused(); }, -1);
}

long Fidxused32(FBFR32 *fbfr) {
  FBFR32_CHECK(-1, fbfr);
  return 0;
}

int Findex32(FBFR32 *fbfr, FLDOCC32 intvl __attribute__((unused))) {
  FBFR32_CHECK(-1, fbfr);
  // pinned on Oracle 12.2.2: indexing a buffer answers 1; fuxedo
  // keeps buffers unindexed, which is a valid indexed state
  return 1;
}

int Funindex32(FBFR32 *fbfr) {
  FBFR32_CHECK(-1, fbfr);
  return 0;
}

int Frstrindex32(FBFR32 *fbfr, FLDOCC32 numidx __attribute__((unused))) {
  FBFR32_CHECK(-1, fbfr);
  // pinned on Oracle 12.2.2: see Findex32
  return 1;
}

int Fchg32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 oc, char *value,
           FLDLEN32 len) {
  FBFR32_CHECK(-1, fbfr);
  FLDID32_CHECK(-1, fieldid);
  return fux::fml32::exception_boundary(
      [&] { return fbfr->chg(fieldid, oc, value, len); }, -1);
}

int Fadd32(FBFR32 *fbfr, FLDID32 fieldid, char *value, FLDLEN32 len) {
  FBFR32_CHECK(-1, fbfr);
  FLDID32_CHECK(-1, fieldid);
  return fux::fml32::exception_boundary(
      [&] {
        auto oc = fbfr->occur(fieldid);
        return fbfr->chg(fieldid, oc, value, len);
      },
      -1);
}

int Fappend32(FBFR32 *fbfr, FLDID32 fieldid, char *value, FLDLEN32 len) {
  return Fadd32(fbfr, fieldid, value, len);
}

namespace {

template <typename T>
int compare_scalar(const char *a, const char *b) {
  T av, bv;
  memcpy(&av, a, sizeof(av));
  memcpy(&bv, b, sizeof(bv));
  return av < bv ? -1 : av > bv ? 1 : 0;
}

int compare_values32(FLDID32 fieldid, const char *av, const char *bv,
                     FLDLEN32 alen, FLDLEN32 blen) {
  switch (Fldtype32(fieldid)) {
    case FLD_SHORT:
      return compare_scalar<short>(av, bv);
    case FLD_LONG:
      return compare_scalar<long>(av, bv);
    case FLD_CHAR:
      return compare_scalar<unsigned char>(av, bv);
    case FLD_FLOAT:
      return compare_scalar<float>(av, bv);
    case FLD_DOUBLE:
      return compare_scalar<double>(av, bv);
    case FLD_STRING:
      return strcmp(av, bv);
    case FLD_CARRAY: {
      auto common = std::min(alen, blen);
      auto cmp = memcmp(av, bv, common);
      if (cmp != 0) return cmp;
      return alen < blen ? -1 : alen > blen ? 1 : 0;
    }
    case FLD_FML32:
      return Fcmp32(reinterpret_cast<FBFR32 *>(const_cast<char *>(av)),
                    reinterpret_cast<FBFR32 *>(const_cast<char *>(bv)));
    case FLD_VIEW32: {
      auto a = reinterpret_cast<const FVIEWFLD *>(av);
      auto b = reinterpret_cast<const FVIEWFLD *>(bv);
      auto names = strcmp(a->vname, b->vname);
      if (names != 0) return names;
      auto common = std::min(alen, blen);
      auto cmp = memcmp(fview_data(a), fview_data(b), common);
      if (cmp != 0) return cmp;
      return alen < blen ? -1 : alen > blen ? 1 : 0;
    }
    default:
      FERROR(FEBADOP, "unsupported field type for comparison");
      return -2;
  }
}

}  // namespace

int Fcmp32(FBFR32 *fbfr1, FBFR32 *fbfr2) {
  FBFR32_CHECK(-2, fbfr1);
  FBFR32_CHECK(-2, fbfr2);
  return fux::fml32::exception_boundary(
      [&] {
        FLDID32 id1 = FIRSTFLDID, id2 = FIRSTFLDID;
        FLDOCC32 oc1 = 0, oc2 = 0;
        for (;;) {
          auto r1 = Fnext32(fbfr1, &id1, &oc1, nullptr, nullptr);
          auto r2 = Fnext32(fbfr2, &id2, &oc2, nullptr, nullptr);
          if (r1 < 0 || r2 < 0) return -2;
          if (r1 == 0 || r2 == 0) {
            return r1 == r2 ? 0 : r1 == 0 ? -1 : 1;
          }
          if (id1 != id2) return id1 < id2 ? -1 : 1;
          FLDLEN32 len1 = 0, len2 = 0;
          auto v1 = Ffind32(fbfr1, id1, oc1, &len1);
          auto v2 = Ffind32(fbfr2, id2, oc2, &len2);
          if (v1 == nullptr || v2 == nullptr) return -2;
          auto cmp = compare_values32(id1, v1, v2, len1, len2);
          if (cmp != 0) return cmp < 0 ? -1 : 1;
        }
      },
      -2);
}

char *Fvals32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 oc) {
  return Ffind32(fbfr, fieldid, oc, nullptr);
}

long Fvall32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 oc) {
  FBFR32_CHECK(-1, fbfr);
  FLDID32_CHECK(-1, fieldid);
  return fux::fml32::exception_boundary(
      [&] {
        auto v = fbfr->find(fieldid, oc, nullptr);
        if (v == nullptr) return -1L;
        switch (Fldtype32(fieldid)) {
          case FLD_SHORT: {
            short value;
            memcpy(&value, v, sizeof(value));
            return static_cast<long>(value);
          }
          case FLD_LONG: {
            long value;
            memcpy(&value, v, sizeof(value));
            return value;
          }
          case FLD_CHAR:
            return static_cast<long>(static_cast<unsigned char>(*v));
          case FLD_FLOAT: {
            float value;
            memcpy(&value, v, sizeof(value));
            return static_cast<long>(value);
          }
          case FLD_DOUBLE: {
            double value;
            memcpy(&value, v, sizeof(value));
            return static_cast<long>(value);
          }
          case FLD_STRING:
            return atol(v);
          default:
            FERROR(FTYPERR, "field cannot be converted to long");
            return -1L;
        }
      },
      -1L);
}

char *Ffind32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 oc, FLDLEN32 *len) {
  FBFR32_CHECK(nullptr, fbfr);
  FLDID32_CHECK(nullptr, fieldid);
  return fux::fml32::exception_boundary(
      [&] { return fbfr->find(fieldid, oc, len); }, nullptr);
}
char *Ffindlast32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 *oc, FLDLEN32 *len) {
  FBFR32_CHECK(nullptr, fbfr);
  FLDID32_CHECK(nullptr, fieldid);
  return fux::fml32::exception_boundary(
      [&] { return fbfr->findlast(fieldid, oc, len); }, nullptr);
}
int Fpres32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 oc) {
  FBFR32_CHECK(-1, fbfr);
  FLDID32_CHECK(-1, fieldid);
  return fux::fml32::exception_boundary([&] { return fbfr->pres(fieldid, oc); },
                                        -1);
}

FLDOCC32 Foccur32(FBFR32 *fbfr, FLDID32 fieldid) {
  FBFR32_CHECK(-1, fbfr);
  FLDID32_CHECK(-1, fieldid);
  return fux::fml32::exception_boundary([&] { return fbfr->occur(fieldid); },
                                        -1);
}

long Flen32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 oc) {
  FBFR32_CHECK(-1, fbfr);
  FLDID32_CHECK(-1, fieldid);
  return fux::fml32::exception_boundary([&] { return fbfr->len(fieldid, oc); },
                                        -1);
}

int Fprint32(FBFR32 *fbfr) {
  FBFR32_CHECK(-1, fbfr);
  return fux::fml32::exception_boundary([&] { return fbfr->fprint(stdout); },
                                        -1);
}

FLDOCC32 Fnum32(FBFR32 *fbfr) {
  FBFR32_CHECK(-1, fbfr);
  return fux::fml32::exception_boundary([&] { return fbfr->fnum(); }, -1);
}

int Fsprint32(FBFR32 *fbfr, char *s) {
  FBFR32_CHECK(-1, fbfr);
  if (s == nullptr) {
    // the platform crashes on a NULL destination (12.2.2)
    FERROR(FEINVAL, "s is NULL");
    return -1;
  }
  return fux::fml32::exception_boundary(
      [&] {
        // no bounds checking, like the platform: the caller sizes s
        char *stage = nullptr;
        size_t stage_len = 0;
#ifdef HAVE_OPEN_MEMSTREAM
        FILE *mem = open_memstream(&stage, &stage_len);
#else
        // Solaris 10 has no open_memstream; stage through a scratch file
        FILE *mem = tmpfile();
#endif
        if (mem == nullptr) {
          FERROR(FNOSPACE, "");
          return -1;
        }
        int rc = fbfr->fprint(mem);
#ifndef HAVE_OPEN_MEMSTREAM
        stage_len = static_cast<size_t>(ftell(mem));
        rewind(mem);
        stage = static_cast<char *>(malloc(stage_len + 1));
        if (stage == nullptr) {
          fclose(mem);
          FERROR(FNOSPACE, "");
          return -1;
        }
        stage_len = fread(stage, 1, stage_len, mem);
        stage[stage_len] = 0;
#endif
        fclose(mem);
        if (rc != -1) {
          memcpy(s, stage, stage_len + 1);
        }
        free(stage);
        return rc;
      },
      -1);
}

int Ffprint32(FBFR32 *fbfr, FILE *iop) {
  FBFR32_CHECK(-1, fbfr);
  return fux::fml32::exception_boundary([&] { return fbfr->fprint(iop); }, -1);
}

int Fdel32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 oc) {
  FBFR32_CHECK(-1, fbfr);
  FLDID32_CHECK(-1, fieldid);
  return fux::fml32::exception_boundary([&] { return fbfr->del(fieldid, oc); },
                                        -1);
}

int Fdelall32(FBFR32 *fbfr, FLDID32 fieldid) {
  FBFR32_CHECK(-1, fbfr);
  FLDID32_CHECK(-1, fieldid);
  return fux::fml32::exception_boundary([&] { return fbfr->delall(fieldid); },
                                        -1);
}

int Fget32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 oc, char *loc,
           FLDLEN32 *maxlen) {
  FBFR32_CHECK(-1, fbfr);
  FLDID32_CHECK(-1, fieldid);
  return fux::fml32::exception_boundary(
      [&] { return fbfr->get(fieldid, oc, loc, maxlen); }, -1);
}

int Fgetlast32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 *oc, char *loc,
               FLDLEN32 *maxlen) {
  FBFR32_CHECK(-1, fbfr);
  FLDID32_CHECK(-1, fieldid);
  return fux::fml32::exception_boundary(
      [&] {
        FLDOCC32 last = 0;
        FLDLEN32 len = 0;
        if (fbfr->findlast(fieldid, &last, &len) == nullptr) return -1;
        if (oc != nullptr) *oc = last;
        return fbfr->get(fieldid, last, loc, maxlen);
      },
      -1);
}

int Fnext32(FBFR32 *fbfr, FLDID32 *fieldid, FLDOCC32 *oc, char *value,
            FLDLEN32 *len) {
  FBFR32_CHECK(-1, fbfr);
  return fux::fml32::exception_boundary(
      [&] { return fbfr->next(fieldid, oc, value, len); }, -1);
}
int Fcpy32(FBFR32 *dest, FBFR32 *src) {
  FBFR32_CHECK(-1, dest);
  FBFR32_CHECK(-1, src);
  return fux::fml32::exception_boundary([&] { return dest->cpy(src); }, -1);
}
char *Fgetalloc32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 oc,
                  FLDLEN32 *extralen) {
  FBFR32_CHECK(nullptr, fbfr);
  FLDID32_CHECK(nullptr, fieldid);
  return fux::fml32::exception_boundary(
      [&] { return fbfr->getalloc(fieldid, oc, extralen); }, nullptr);
}
char *Fgetsa32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 oc, FLDLEN32 *len) {
  FBFR32_CHECK(nullptr, fbfr);
  FLDID32_CHECK(nullptr, fieldid);
  return fux::fml32::exception_boundary(
      [&]() -> char * {
        FLDLEN32 vlen = 0;
        char *value = fbfr->find(fieldid, oc, &vlen);
        if (value == nullptr) {
          return nullptr;
        }
        FLDLEN32 tlen = 0;
        char *cvt =
            Ftypcvt32(&tlen, FLD_STRING, value, Fldtype32(fieldid), vlen);
        if (cvt == nullptr) {
          return nullptr;
        }
        // the caller owns the copy; the platform crashes when handed a
        // non-NULL len (both 12.2.2 and 22.1.1), here it is simply set
        char *out = static_cast<char *>(malloc(tlen));
        if (out == nullptr) {
          FERROR(FNOSPACE, "");
          return nullptr;
        }
        memcpy(out, cvt, tlen);
        if (len != nullptr) {
          *len = tlen;
        }
        return out;
      },
      nullptr);
}
int Fdelete32(FBFR32 *fbfr, FLDID32 *fieldid) {
  FBFR32_CHECK(-1, fbfr);
  return fux::fml32::exception_boundary([&] { return fbfr->xdelete(fieldid); },
                                        -1);
}
int Fproj32(FBFR32 *fbfr, FLDID32 *fieldid) {
  FBFR32_CHECK(-1, fbfr);
  if (fieldid == nullptr) {
    FERROR(FEINVAL, "fieldid is NULL");
    return -1;
  }
  return fux::fml32::exception_boundary([&] { return fbfr->proj(fieldid); },
                                        -1);
}
int Fprojcpy32(FBFR32 *dest, FBFR32 *src, FLDID32 *fieldid) {
  FBFR32_CHECK(-1, dest);
  if (fieldid == nullptr) {
    FERROR(FEINVAL, "fieldid is NULL");
    return -1;
  }
  FBFR32_CHECK(-1, src);
  return fux::fml32::exception_boundary(
      [&] { return dest->projcpy(src, fieldid); }, -1);
}
int Fupdate32(FBFR32 *dest, FBFR32 *src) {
  FBFR32_CHECK(-1, dest);
  FBFR32_CHECK(-1, src);
  return fux::fml32::exception_boundary([&] { return dest->update(src); }, -1);
}
int Fjoin32(FBFR32 *dest, FBFR32 *src) {
  FBFR32_CHECK(-1, dest);
  FBFR32_CHECK(-1, src);
  return fux::fml32::exception_boundary([&] { return dest->join(src); }, -1);
}
int Fojoin32(FBFR32 *dest, FBFR32 *src) {
  FBFR32_CHECK(-1, dest);
  FBFR32_CHECK(-1, src);
  return fux::fml32::exception_boundary([&] { return dest->ojoin(src); }, -1);
}
long Fchksum32(FBFR32 *fbfr) {
  FBFR32_CHECK(-1, fbfr);
  return fux::fml32::exception_boundary([&] { return fbfr->chksum(); }, -1);
}


// The platform's double->string conversion (pinned on Oracle 12.2.2):
// fixed notation with prec = max(0, sig-1 - floor(log10|x|)) inside a
// window around 1e+-98, scientific %.17e outside it, and plain %f for
// zero. sig is 16 for doubles and 7 for floats (their C float
// precision). std::to_string's uniform %f diverges wildly (666.0
// prints as "666.000000" there, "666.0000000000000" on the platform).
static std::string dtostr(double v, int sig) {
  if (v == 0.0) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%f", v);
    return buf;
  }
  double a = v < 0 ? -v : v;
  if (a < 1.0000000000000001e-98 || a >= 9.999999999999999e97) {
    char buf[40];
    snprintf(buf, sizeof(buf), "%.17e", v);
    return buf;
  }
  char ebuf[32];
  snprintf(ebuf, sizeof(ebuf), "%.16e", a);
  int exp10 = atoi(strchr(ebuf, 'e') + 1);
  int prec = sig - 1 - exp10;
  if (prec < 0) {
    prec = 0;
  }
  std::string out(static_cast<size_t>(exp10 > 0 ? exp10 : 0) + prec + 8,
                  '\0');
  int n = snprintf(&out[0], out.size(), "%.*f", prec, v);
  out.resize(static_cast<size_t>(n));
  return out;
}

static std::string numtostr(double v) { return dtostr(v, 16); }
// floats print with 7 significant digits and never reach the
// scientific window (pinned on 12.2.2: 1234.5f -> "1234.500")
static std::string numtostr(float v) { return dtostr(v, 7); }
template <typename T>
static std::string numtostr(T v) {
  return std::to_string(v);
}

// Ftypcvt32() reads land on a fielded-buffer pointer at an alignment the
// platform does not guarantee (SPARC traps misaligned loads)
template <typename T>
static T load_fld(const char *p) {
  T v;
  std::memcpy(&v, p, sizeof(v));
  return v;
}

char *Ftypcvt32(FLDLEN32 *tolen, int totype, char *fromval, int fromtype,
                FLDLEN32 fromlen) {
  if (fux::fml32::ftypcvt_toval == nullptr) {
    fux::fml32::ftypcvt_toval = new std::string;
  }
  auto &toval = *fux::fml32::ftypcvt_toval;

  if (tolen == nullptr) {
    FERROR(FEINVAL, "tolen is NULL");
    return nullptr;
  }
  if (fromval == nullptr) {
    FERROR(FEINVAL, "fromval is NULL");
    return nullptr;
  }

#define COPY_N(what)                                                 \
  auto to = what;                                                    \
  toval.resize(sizeof(to));                                          \
  std::copy_n(reinterpret_cast<char *>(&to), sizeof(to), &toval[0]); \
  *tolen = sizeof(to)

#define TYPCVT(what)                                         \
  auto from = what;                                          \
  if (totype == FLD_SHORT) {                                 \
    COPY_N(static_cast<short>(from));                        \
  } else if (totype == FLD_CHAR) {                           \
    COPY_N(static_cast<char>(from));                         \
  } else if (totype == FLD_FLOAT) {                          \
    COPY_N(static_cast<float>(from));                        \
  } else if (totype == FLD_LONG) {                           \
    COPY_N(static_cast<long>(from));                         \
  } else if (totype == FLD_DOUBLE) {                         \
    COPY_N(static_cast<double>(from));                       \
  } else if (totype == FLD_STRING) {                         \
    toval = numtostr(from);                                  \
    *tolen = toval.size() + 1;                               \
  } else if (totype == FLD_CARRAY) {                         \
    /* carray is opaque bytes: exact length, no terminator */ \
    toval = numtostr(from);                                  \
    *tolen = toval.size();                                   \
  } else {                                                   \
    FERROR(FTYPERR, "");                                     \
    return nullptr;                                          \
  }

#define TYPCVTS                                              \
  if (totype == FLD_SHORT) {                                 \
    COPY_N(static_cast<short>(atol(from.c_str())));          \
  } else if (totype == FLD_CHAR) {                           \
    COPY_N(static_cast<char>(from[0]));                      \
  } else if (totype == FLD_FLOAT) {                          \
    COPY_N(static_cast<float>(atof(from.c_str())));          \
  } else if (totype == FLD_LONG) {                           \
    COPY_N(static_cast<long>(atol(from.c_str())));           \
  } else if (totype == FLD_DOUBLE) {                         \
    COPY_N(static_cast<double>(atof(from.c_str())));         \
  } else if (totype == FLD_STRING) {                         \
    toval = from;                                            \
    *tolen = from.size() + 1;                                \
  } else if (totype == FLD_CARRAY) {                         \
    /* carray is opaque bytes: exact length, no terminator */ \
    toval = from;                                            \
    *tolen = from.size();                                    \
  } else {                                                   \
    FERROR(FTYPERR, "");                                     \
    return nullptr;                                          \
  }

  return fux::fml32::exception_boundary(
      [&]() -> char * {
        if (fromtype == FLD_SHORT) {
          TYPCVT(load_fld<short>(fromval));
        } else if (fromtype == FLD_CHAR) {
          if (totype == FLD_STRING) {
            toval.resize(1);
            toval[0] = *fromval;
            *tolen = toval.size() + 1;
          } else if (totype == FLD_CARRAY) {
            toval.resize(1);
            toval[0] = *fromval;
            *tolen = 1;
          } else {
            TYPCVT(load_fld<char>(fromval));
          }
        } else if (fromtype == FLD_FLOAT) {
          TYPCVT(load_fld<float>(fromval));
        } else if (fromtype == FLD_LONG) {
          TYPCVT(load_fld<long>(fromval));
        } else if (fromtype == FLD_DOUBLE) {
          TYPCVT(load_fld<double>(fromval));
        } else if (fromtype == FLD_STRING) {
          auto from = std::string(fromval);
          TYPCVTS;
        } else if (fromtype == FLD_CARRAY) {
          auto from = std::string(fromval, fromlen);
          TYPCVTS;
        } else {
          // pinned on Oracle 12.2.2: an unknown source or target
          // type in a CF* call is FTYPERR, not FEBADOP
          FERROR(FTYPERR, "");
          return nullptr;
        }
        return &toval[0];
      },
      nullptr);
}

FLDOCC32 Ffindocc32(FBFR32 *fbfr, FLDID32 fieldid, char *value, FLDLEN32 len) {
  FBFR32_CHECK(-1, fbfr);
  FLDID32_CHECK(-1, fieldid);
  return fux::fml32::exception_boundary(
      [&] { return fbfr->findocc(fieldid, value, len); }, -1);
}

int Fconcat32(FBFR32 *dest, FBFR32 *src) {
  FBFR32_CHECK(-1, dest);
  FBFR32_CHECK(-1, src);
  return fux::fml32::exception_boundary([&] { return dest->concat(src); }, -1);
}

int CFadd32(FBFR32 *fbfr, FLDID32 fieldid, char *value, FLDLEN32 len,
            int type) {
  FBFR32_CHECK(-1, fbfr);
  FLDID32_CHECK(-1, fieldid);

  return fux::fml32::exception_boundary(
      [&] {
        FLDLEN32 flen;
        auto cvtvalue = Ftypcvt32(&flen, Fldtype32(fieldid), value, type, len);
        if (cvtvalue == nullptr) {
          return -1;
        }
        auto oc = fbfr->occur(fieldid);
        return fbfr->chg(fieldid, oc, cvtvalue, flen);
      },
      -1);
}

int CFchg32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 oc, char *value,
            FLDLEN32 len, int type) {
  FBFR32_CHECK(-1, fbfr);
  FLDID32_CHECK(-1, fieldid);

  FLDLEN32 flen;
  auto cvtvalue = Ftypcvt32(&flen, Fldtype32(fieldid), value, type, len);
  if (cvtvalue == nullptr) {
    return -1;
  }
  return fux::fml32::exception_boundary(
      [&] { return fbfr->chg(fieldid, oc, cvtvalue, flen); }, -1);
}

FLDOCC32 CFfindocc32(FBFR32 *fbfr, FLDID32 fieldid, char *value, FLDLEN32 len,
                     int type) {
  FBFR32_CHECK(-1, fbfr);
  FLDID32_CHECK(-1, fieldid);

  FLDLEN32 flen;
  auto cvtvalue = Ftypcvt32(&flen, Fldtype32(fieldid), value, type, len);
  if (cvtvalue == nullptr) {
    return -1;
  }
  return fux::fml32::exception_boundary(
      [&] { return fbfr->findocc(fieldid, cvtvalue, flen); }, -1);
}

char *CFfind32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 oc, FLDLEN32 *len,
               int type) {
  FBFR32_CHECK(nullptr, fbfr);
  FLDID32_CHECK(nullptr, fieldid);

  FLDLEN32 local_flen;
  if (len == nullptr) {
    len = &local_flen;
  }
  return fux::fml32::exception_boundary(
      [&]() -> char * {
        auto res = fbfr->find(fieldid, oc, len);
        if (res == nullptr) {
          return nullptr;
        }
        return Ftypcvt32(len, type, res, Fldtype32(fieldid), *len);
      },
      nullptr);
}

int CFget32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 oc, char *buf,
            FLDLEN32 *len, int type) {
  FBFR32_CHECK(-1, fbfr);
  FLDID32_CHECK(-1, fieldid);

  FLDLEN32 rlen = 0;
  FLDLEN32 local_flen;
  // pinned on Oracle 12.2.2: a NULL buffer with a NULL length is the
  // presence-check form (1 when the field occurrence exists, -1 with
  // FNOTPRES when it does not); a NULL buffer with a real length is
  // FNOSPACE. Without the guard fuxedo copied into NULL (segfault)
  bool presence_only = buf == nullptr && len == nullptr;
  if (len == nullptr) {
    len = &local_flen;
  } else {
    rlen = *len;
  }
  auto res = CFfind32(fbfr, fieldid, oc, len, type);
  if (res == nullptr) {
    return -1;
  }
  if (presence_only) {
    return 1;
  }
  if (buf == nullptr || (rlen != 0 && *len > rlen)) {
    FERROR(FNOSPACE, "");
    return -1;
  }
  std::copy_n(res, *len, buf);
  return 1;
}

char *CFgetalloc32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 oc, int type,
                   FLDLEN32 *extralen) {
  FBFR32_CHECK(nullptr, fbfr);
  FLDID32_CHECK(nullptr, fieldid);
  return fux::fml32::exception_boundary(
      [&]() -> char * {
        FLDLEN32 len = 0;
        auto value = CFfind32(fbfr, fieldid, oc, &len, type);
        if (value == nullptr) return nullptr;
        auto extra = extralen == nullptr ? 0 : *extralen;
        auto out = static_cast<char *>(malloc(len + extra));
        if (out == nullptr) {
          FERROR(FMALLOC, "allocation failed");
          return nullptr;
        }
        memcpy(out, value, len);
        if (extralen != nullptr) *extralen = len + extra;
        return out;
      },
      nullptr);
}

int Fextread32(FBFR32 *fbfr, FILE *iop) {
  FBFR32_CHECK(-1, fbfr);
  return fux::fml32::exception_boundary(
      [&] {
        auto p = extreader(iop);
        bool ok;
        try {
          ok = p.parse();
        } catch (const extreader::unknown_field &) {
          FERROR(FBADNAME, "");
          return -1;
        } catch (const basic_parser_error &) {
          FERROR(FSYNTAX, "");
          return -1;
        }
        if (!ok) {
          // the platform's end-of-input convention: FEUNIX, errno left
          // alone, so callers can tell EOF from real failures
          FERROR(FEUNIX, "end of input");
          return -1;
        }
        return fbfr->cpy(p.get());
      },
      -1);
}

int Fwrite32(FBFR32 *fbfr, FILE *iop) {
  FBFR32_CHECK(-1, fbfr);
  return fux::fml32::exception_boundary([&] { return fbfr->write(iop); }, -1);
}

int Fread32(FBFR32 *fbfr, FILE *iop) {
  FBFR32_CHECK(-1, fbfr);
  return fux::fml32::exception_boundary([&] { return fbfr->read(iop); }, -1);
}

char *Ffinds32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 oc) {
  return CFfind32(fbfr, fieldid, oc, nullptr, FLD_STRING);
}

// the string-parameterized family converts like the CF* calls with
// a FLD_STRING type; Fchgs32 upserts - a change when the occurrence
// exists, an add otherwise, with empty-string gaps (pinned on 12.2.2,
// tmp/fsprobe: chgs on a missing field or a beyond-end occurrence
// extends the field, gap occurrences hold converted "")
int Fadds32(FBFR32 *fbfr, FLDID32 fieldid, char *value) {
  FBFR32_CHECK(-1, fbfr);
  FLDID32_CHECK(-1, fieldid);
  return CFadd32(fbfr, fieldid, value, 0, FLD_STRING);
}
int Fchgs32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 oc, char *value) {
  FBFR32_CHECK(-1, fbfr);
  FLDID32_CHECK(-1, fieldid);
  auto have = Foccur32(fbfr, fieldid);
  if (have == -1) {
    return -1;
  }
  if (oc < have) {
    return CFchg32(fbfr, fieldid, oc, value, 0, FLD_STRING);
  }
  for (auto i = have; i < oc; i++) {
    if (CFadd32(fbfr, fieldid, const_cast<char *>(""), 0, FLD_STRING) ==
        -1) {
      return -1;
    }
  }
  return CFadd32(fbfr, fieldid, value, 0, FLD_STRING);
}
int Fgets32(FBFR32 *fbfr, FLDID32 fieldid, FLDOCC32 oc, char *buf) {
  return CFget32(fbfr, fieldid, oc, buf, nullptr, FLD_STRING);
}
