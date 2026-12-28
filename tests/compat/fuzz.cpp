// Property tests over random FML16/FML32 buffer histories. Every mutation
// is checked against a reference model built in parallel, and snapshots
// round-trip through tpexport/tpimport with identical content. The seed
// is fixed so the history is reproducible, and it must behave identically
// under fuxedo and the platform libraries.
#include <catch.hpp>

#include <atmi.h>
#include <fml32.h>
#include <fml.h>

#include <cfloat>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <numeric>
#include <random>
#include <string>
#include <type_traits>
#include <vector>

namespace {

struct Rng {
  std::mt19937_64 mt;
  explicit Rng(uint64_t seed) : mt(seed) {}
  size_t pick(size_t n) { return (size_t)(mt() % n); }
  long between(long lo, long hi) {
    return lo + (long)(mt() % (uint64_t)(hi - lo + 1));
  }
};

std::string bytes_of(const void *p, size_t n) {
  return std::string(static_cast<const char *>(p), n);
}

std::string gen_short(Rng &r) {
  static const short pool[] = {0, 1, -1, SHRT_MIN, SHRT_MAX};
  short v = r.pick(2) ? pool[r.pick(5)] : (short)r.between(-32768, 32767);
  return bytes_of(&v, sizeof v);
}

std::string gen_long(Rng &r) {
  // the export encoding narrows longs to 32 bits; staying inside that
  // range keeps the round-trip an identity on every compat mode
  static const long pool[] = {0, 1, -1, INT32_MIN, INT32_MAX};
  long v = r.pick(2) ? pool[r.pick(5)] : (long)(int32_t)r.mt();
  return bytes_of(&v, sizeof v);
}

std::string gen_char(Rng &r) {
  char c = (char)(r.mt() & 0xff);
  return bytes_of(&c, 1);
}

template <typename T, typename U>
std::string fp_bytes(Rng &r, const T *pool, size_t npool) {
  T v;
  if (r.pick(2)) {
    v = pool[r.pick(npool)];
  } else {
    U bits;
    do {
      bits = (U)r.mt();
      std::memcpy(&v, &bits, sizeof v);
    } while (std::isnan(v));
  }
  return bytes_of(&v, sizeof v);
}

std::string gen_float(Rng &r) {
  static const float pool[] = {0.0f,  -0.0f, 1.5f,  -1.5f,
                               FLT_MAX, -FLT_MAX, INFINITY, -INFINITY};
  return fp_bytes<float, uint32_t>(r, pool, 8);
}

std::string gen_double(Rng &r) {
  static const double pool[] = {0.0,  -0.0, 1.5,  -1.5,
                                DBL_MAX, -DBL_MAX, INFINITY, -INFINITY};
  return fp_bytes<double, uint64_t>(r, pool, 8);
}

std::string gen_string(Rng &r) {
  size_t len = (size_t)r.between(0, 24);
  if (r.pick(20) == 0) len = (size_t)r.between(25, 700);
  std::string s(len + 1, '\0');
  for (size_t i = 0; i < len; i++) s[i] = (char)r.between(32, 126);
  return s;  // carries the terminating null
}

std::string gen_carray(Rng &r) {
  size_t len = (size_t)r.between(1, 24);
  if (r.pick(20) == 0) len = (size_t)r.between(25, 700);
  std::string s(len, '\0');
  for (size_t i = 0; i < len; i++) s[i] = (char)(r.mt() & 0xff);
  return s;
}

std::string gen_value(Rng &r, int type) {
  switch (type) {
    case FLD_SHORT: return gen_short(r);
    case FLD_LONG: return gen_long(r);
    case FLD_CHAR: return gen_char(r);
    case FLD_FLOAT: return gen_float(r);
    case FLD_DOUBLE: return gen_double(r);
    case FLD_STRING: return gen_string(r);
    default: return gen_carray(r);
  }
}

struct Api32 {
  using B = FBFR32;
  using Id = FLDID32;
  using Occ = FLDOCC32;
  using Len = FLDLEN32;
  static B *alloc(Len len) {
    return reinterpret_cast<B *>(
        tpalloc(const_cast<char *>(tpname()), nullptr, len));
  }
  static void freeb(B *b) { tpfree(reinterpret_cast<char *>(b)); }
  static Id find(const char *name) { return Fldid32(const_cast<char *>(name)); }
  static int add(B *b, Id f, char *v, Len l) { return Fadd32(b, f, v, l); }
  static int chg(B *b, Id f, Occ o, char *v, Len l) {
    return Fchg32(b, f, o, v, l);
  }
  static int del(B *b, Id f, Occ o) { return Fdel32(b, f, o); }
  static int delall(B *b, Id f) { return Fdelall32(b, f); }
  static int concat(B *d, B *s) { return Fconcat32(d, s); }
  static int pres(B *b, Id f) { return Fpres32(b, f, 0); }
  static int get(B *b, Id f, Occ o, char *v, Len *l) {
    return Fget32(b, f, o, v, l);
  }
  static Occ occur(B *b, Id f) { return Foccur32(b, f); }
  static Occ num(B *b) { return Fnum32(b); }
  static int cpy(B *d, B *s) { return Fcpy32(d, s); }
  static long size(B *b) { return Fsizeof32(b); }
  static int next(B *b, Id *f, Occ *o, char *v, Len *l) {
    return Fnext32(b, f, o, v, l);
  }
  static int err() { return Ferror32; }
  static const char *tpname() { return "FML32"; }
  static int fldtype(Id f) { return Fldtype32(f); }
};

struct Api16 {
  using B = FBFR;
  using Id = FLDID;
  using Occ = FLDOCC;
  using Len = FLDLEN;
  static B *alloc(Len len) {
    return reinterpret_cast<B *>(
        tpalloc(const_cast<char *>(tpname()), nullptr, len));
  }
  static void freeb(B *b) { tpfree(reinterpret_cast<char *>(b)); }
  static Id find(const char *name) { return Fldid(const_cast<char *>(name)); }
  static int add(B *b, Id f, char *v, Len l) { return Fadd(b, f, v, l); }
  static int chg(B *b, Id f, Occ o, char *v, Len l) {
    return Fchg(b, f, o, v, l);
  }
  static int del(B *b, Id f, Occ o) { return Fdel(b, f, o); }
  static int delall(B *b, Id f) { return Fdelall(b, f); }
  static int concat(B *d, B *s) { return Fconcat(d, s); }
  static int pres(B *b, Id f) { return Fpres(b, f, 0); }
  static int get(B *b, Id f, Occ o, char *v, Len *l) {
    return Fget(b, f, o, v, l);
  }
  static Occ occur(B *b, Id f) { return Foccur(b, f); }
  static Occ num(B *b) { return Fnum(b); }
  static int cpy(B *d, B *s) { return Fcpy(d, s); }
  static long size(B *b) { return Fsizeof(b); }
  static int next(B *b, Id *f, Occ *o, char *v, Len *l) {
    return Fnext(b, f, o, v, l);
  }
  static int err() { return Ferror; }
  static const char *tpname() { return "FML"; }
  static int fldtype(Id f) { return Fldtype(f); }
};

struct Pool {
  const char *name;
  int type;
};

// names resolvable from the field tables the suite runs with
const Pool kPool32[] = {
    {"fld_short", FLD_SHORT}, {"AGE", FLD_SHORT},   {"FLONG", FLD_LONG},
    {"DEPT", FLD_LONG},       {"fld_long", FLD_LONG}, {"FCHAR", FLD_CHAR},
    {"SEX", FLD_CHAR},        {"fld_char", FLD_CHAR}, {"SALARY", FLD_FLOAT},
    {"fld_float", FLD_FLOAT}, {"fld_double", FLD_DOUBLE},
    {"fld_string", FLD_STRING}, {"NAME", FLD_STRING},
    {"FIRSTNAME", FLD_STRING}, {"VALUE", FLD_STRING},
    {"EMPID", FLD_CARRAY},    {"fld_carray", FLD_CARRAY},
};

const Pool kPool16[] = {
    {"VS16", FLD_SHORT}, {"VNUMS16", FLD_SHORT}, {"VL16", FLD_LONG},
    {"VC16", FLD_CHAR},  {"VF16", FLD_FLOAT},    {"VD16", FLD_DOUBLE},
    {"VSTR16", FLD_STRING}, {"VNAMES16", FLD_STRING}, {"VCA16", FLD_CARRAY},
};

template <typename A>
struct Engine {
  using B = typename A::B;
  using Id = typename A::Id;
  using Occ = typename A::Occ;
  using Model = std::map<Id, std::vector<std::string>>;

  std::vector<Id> by_type[7];
  typename A::Len buflen;
  // the export encoding narrows longs to 32 bits: 12.x sign-extends on
  // import, 22.x zero-extends; detected at runtime so one source builds
  // against every generation (pattern from the fml32 export tests)
  bool zero_extend = false;

  explicit Engine(typename A::Len len) : buflen(len) {
    const Pool *p = std::is_same<A, Api32>::value ? kPool32 : kPool16;
    size_t n = std::is_same<A, Api32>::value
                   ? sizeof(kPool32) / sizeof(kPool32[0])
                   : sizeof(kPool16) / sizeof(kPool16[0]);
    for (size_t i = 0; i < n; i++) {
      Id f = A::find(p[i].name);
      REQUIRE(f != BADFLDID);
      REQUIRE(A::fldtype(f) == p[i].type);
      by_type[p[i].type].push_back(f);
    }
    for (int t = 0; t < 7; t++) REQUIRE(!by_type[t].empty());

    B *probe = A::alloc(512);
    REQUIRE(probe != nullptr);
    std::vector<char> wire(2048);
    long probeval = -1L;  // -1 survives the export on both generations
    long olen = (long)wire.size();
    REQUIRE(A::add(probe, by_type[FLD_LONG][0],
                   reinterpret_cast<char *>(&probeval),
                   sizeof probeval) == 1);
    REQUIRE(tpexport(reinterpret_cast<char *>(probe), 0, wire.data(), &olen,
                     0) == 1);
    char *imp = tpalloc(const_cast<char *>(A::tpname()), nullptr, olen);
    REQUIRE(imp != nullptr);
    long ilen = 0;
    REQUIRE(tpimport(wire.data(), olen, &imp, &ilen, 0) == 1);
    long got = 0;
    typename A::Len glen = sizeof got;
    REQUIRE(A::get(reinterpret_cast<B *>(imp), by_type[FLD_LONG][0], 0,
                   reinterpret_cast<char *>(&got), &glen) == 1);
    zero_extend = (got == 4294967295L);
    A::freeb(probe);
    tpfree(imp);
  }

  Id pick_field(Rng &r, int &type) {
    type = (int)r.pick(7);
    return by_type[type][r.pick(by_type[type].size())];
  }

  void verify(B *buf, const Model &m) {
    std::map<Id, std::vector<std::string>> walked;
    Id id = FIRSTFLDID;
    Occ occ = 0;
    char val[2048];
    while (true) {
      typename A::Len len = sizeof(val);
      int rc = A::next(buf, &id, &occ, val, &len);
      REQUIRE((rc == 0 || rc == 1));
      if (rc == 0) break;
      walked[id].emplace_back(val, (size_t)len);
    }
    if (walked != m) {
      std::string diag;
      for (const auto &kv : m) {
        auto it = walked.find(kv.first);
        if (it == walked.end()) {
          diag += "model fid " + std::to_string((long)kv.first) + " (" +
                  std::to_string(kv.second.size()) + " occ) missing; ";
          continue;
        }
        if (it->second != kv.second) {
          diag += "fid " + std::to_string((long)kv.first) + ": model " +
                  std::to_string(kv.second.size()) + " occ vs buffer " +
                  std::to_string(it->second.size()) + " occ; ";
          for (size_t i = 0; i < kv.second.size() && i < it->second.size();
               i++) {
            if (kv.second[i] != it->second[i]) {
              diag += "first diff at occ " + std::to_string(i) + ": lens " +
                      std::to_string(kv.second[i].size()) + "/" +
                      std::to_string(it->second[i].size());
              break;
            }
          }
        }
      }
      for (const auto &kv : walked) {
        if (m.find(kv.first) == m.end())
          diag += "buffer fid " + std::to_string((long)kv.first) +
                  " not in model; ";
      }
      CAPTURE(diag);
      REQUIRE(walked == m);
    } else {
      REQUIRE(walked == m);
    }
    REQUIRE(A::num(buf) ==
            (Occ)std::accumulate(
                m.begin(), m.end(), (size_t)0,
                [](size_t n, const typename Model::value_type &kv) {
                  return n + kv.second.size();
                }));
    for (const auto &kv : m) {
      REQUIRE(A::pres(buf, kv.first) == 1);
      REQUIRE(A::occur(buf, kv.first) == (Occ)kv.second.size());
    }
  }

  // what the model looks like after an export/import round-trip: longs
  // come back narrowed to 32 bits and re-extended per the generation
  Model narrowed(const Model &m) const {
    Model n = m;
    for (auto &kv : n) {
      if (A::fldtype(kv.first) != FLD_LONG) continue;
      for (auto &v : kv.second) {
        if (v.size() != sizeof(long)) continue;
        // value-wise, like the export's narrowing: the low 32 bits of the
        // value, not the first four bytes of the native representation
        // (those are the high half on 64-bit big-endian)
        long orig;
        std::memcpy(&orig, v.data(), sizeof orig);
        uint32_t low = static_cast<uint32_t>(orig);
        long wide = zero_extend ? (long)(uint64_t)low : (long)(int32_t)low;
        v = bytes_of(&wide, sizeof wide);
      }
    }
    return n;
  }

  void roundtrip(B *buf, const Model &m) {
    std::vector<char> exp((size_t)A::size(buf) * 2 + 8192);
    long olen = (long)exp.size();
    int rc = tpexport(reinterpret_cast<char *>(buf), 0, exp.data(), &olen, 0);
    CAPTURE(rc, tperrno);
    REQUIRE(rc == 1);
    char *imp = tpalloc(const_cast<char *>(A::tpname()), nullptr, olen);
    REQUIRE(imp != nullptr);
    long ilen = 0;
    rc = tpimport(exp.data(), olen, &imp, &ilen, 0);
    CAPTURE(rc, tperrno);
    REQUIRE(rc == 1);
    verify(reinterpret_cast<B *>(imp), narrowed(m));
    tpfree(imp);
  }

  void copy_isolation(B *buf, const Model &m) {
    B *copy = A::alloc(buflen);
    REQUIRE(copy != nullptr);
    REQUIRE(A::cpy(copy, buf) == 1);
    verify(copy, m);
    if (!m.empty()) {
      Id f = m.begin()->first;
      REQUIRE(A::delall(copy, f) != -1);
      REQUIRE(A::pres(copy, f) == 0);
    }
    verify(buf, m);  // the original is untouched
    A::freeb(copy);
  }

  void run(uint64_t seed, size_t ops) {
    Rng r(seed);
    B *buf = A::alloc(buflen);
    REQUIRE(buf != nullptr);
    Model m;
    for (size_t i = 0; i < ops; i++) {
      long op = r.between(0, 99);
      if (op < 45) {
        int t;
        Id f = pick_field(r, t);
        std::string v = gen_value(r, t);
        if (A::add(buf, f, const_cast<char *>(v.data()),
                   (typename A::Len)v.size()) == -1) {
          REQUIRE(A::err() == FNOSPACE);
          break;  // buffer full, history ends
        }
        m[f].push_back(v);
      } else if (op < 62) {
        std::vector<Id> present;
        for (const auto &kv : m)
          if (!kv.second.empty()) present.push_back(kv.first);
        if (present.empty()) continue;
        Id f = present[r.pick(present.size())];
        size_t idx = r.pick(m[f].size() + 1);  // one past the last appends
        int t = A::fldtype(f);
        std::string v = gen_value(r, t);
        if (A::chg(buf, f, (Occ)idx, const_cast<char *>(v.data()),
                   (typename A::Len)v.size()) == -1) {
          REQUIRE(A::err() == FNOSPACE);
          break;
        }
        if (idx == m[f].size())
          m[f].push_back(v);
        else
          m[f][idx] = v;
      } else if (op < 78) {
        std::vector<Id> present;
        for (const auto &kv : m)
          if (!kv.second.empty()) present.push_back(kv.first);
        if (present.empty()) continue;
        Id f = present[r.pick(present.size())];
        size_t idx = r.pick(m[f].size());
        REQUIRE(A::del(buf, f, (Occ)idx) == 1);
        m[f].erase(m[f].begin() + (long)idx);
        if (m[f].empty()) m.erase(f);
      } else if (op < 84) {
        if (m.empty()) continue;
        auto it = m.begin();
        std::advance(it, (long)r.pick(m.size()));
        Id f = it->first;
        REQUIRE(A::delall(buf, f) != -1);
        m.erase(f);
      } else if (op < 90) {
        B *side = A::alloc(buflen);
        REQUIRE(side != nullptr);
        Model sm;
        size_t n = (size_t)r.between(2, 5);
        for (size_t k = 0; k < n; k++) {
          int t;
          Id f = pick_field(r, t);
          std::string v = gen_value(r, t);
          if (A::add(side, f, const_cast<char *>(v.data()),
                     (typename A::Len)v.size()) == -1) {
            REQUIRE(A::err() == FNOSPACE);
            break;
          }
          sm[f].push_back(v);
        }
        if (A::concat(buf, side) == -1) {
          REQUIRE(A::err() == FNOSPACE);
          A::freeb(side);
          break;
        }
        A::freeb(side);
        for (auto &kv : sm) {
          auto &dst = m[kv.first];
          dst.insert(dst.end(), kv.second.begin(), kv.second.end());
        }
      } else if (op < 95) {
        roundtrip(buf, m);
      } else {
        copy_isolation(buf, m);
      }
      verify(buf, m);
    }
    roundtrip(buf, m);
    copy_isolation(buf, m);
    verify(buf, m);
    A::freeb(buf);
  }
};

}  // namespace

TEST_CASE("FML32 random histories match a reference model", "[fuzz]") {
  for (uint64_t seed : {0x5eedu, 0xbeefu, 0xf00du}) {
    Engine<Api32> e(65536);
    e.run(seed, 1200);
  }
}

TEST_CASE("FML16 random histories match a reference model", "[fuzz]") {
  for (uint64_t seed : {0x5eedu, 0xbeefu, 0xf00du}) {
    Engine<Api16> e(16384);
    e.run(seed, 700);
  }
}

TEST_CASE("boundary values per type round-trip exactly", "[fuzz]") {
  struct Boundary {
    int type;
    std::vector<std::string> vals;
  };
  const short s_vals[] = {0, 1, -1, SHRT_MIN, SHRT_MAX};
  const long l_vals[] = {0, 1, -1, INT32_MIN, INT32_MAX};
  const long l_wide[] = {LONG_MIN, LONG_MAX};
  // (char)-1, not a bare -1: char is unsigned on some platforms (AIX)
  // and a signed literal narrows in braced init
  const char c_vals[] = {0, 1, (char)-1, (char)127, (char)128, (char)255};
  const float f_vals[] = {0.0f, -0.0f, 1.5f, -1.5f, FLT_MIN, FLT_MAX,
                          -FLT_MAX, INFINITY, -INFINITY};
  const double d_vals[] = {0.0, -0.0, 1.5, -1.5, DBL_MIN, DBL_MAX,
                           -DBL_MAX, INFINITY, -INFINITY};

  std::vector<Boundary> cases;
  for (short v : s_vals)
    cases.push_back({FLD_SHORT, {bytes_of(&v, sizeof v)}});
  for (long v : l_vals)
    cases.push_back({FLD_LONG, {bytes_of(&v, sizeof v)}});
  for (char v : c_vals)
    cases.push_back({FLD_CHAR, {bytes_of(&v, sizeof v)}});
  for (float v : f_vals)
    cases.push_back({FLD_FLOAT, {bytes_of(&v, sizeof v)}});
  for (double v : d_vals)
    cases.push_back({FLD_DOUBLE, {bytes_of(&v, sizeof v)}});
  cases.push_back({FLD_STRING, {std::string("\0", 1)}});
  cases.push_back({FLD_STRING, {std::string(512, 'x') + '\0'}});
  cases.push_back({FLD_CARRAY, {std::string("\xff\x00\x7f", 3)}});
  cases.push_back({FLD_CARRAY, {std::string(512, '\xff')}});

  Engine<Api32> e(8192);
  for (int rep = 0; rep < 2; rep++) {
    Api32::B *buf = Api32::alloc(8192);
    REQUIRE(buf != nullptr);
    Engine<Api32>::Model m;
    for (const Boundary &c : cases) {
      Api32::Id f = e.by_type[c.type][0];
      for (const std::string &v : c.vals) {
        if (rep == 0) {
          REQUIRE(Api32::add(buf, f, const_cast<char *>(v.data()),
                             (Api32::Len)v.size()) == 1);
        } else {
          REQUIRE(Api32::chg(buf, f, 0, const_cast<char *>(v.data()),
                             (Api32::Len)v.size()) == 1);
          m[f].assign(1, v);
          continue;
        }
        m[f].push_back(v);
      }
    }
    e.verify(buf, m);
    e.roundtrip(buf, m);
    Api32::freeb(buf);
  }

  // 64-bit extremes stay reachable through the buffer API; the export
  // encoding narrows longs to 32 bits, so these verify through the
  // walk only, without a tpexport round-trip
  Api32::B *wide = Api32::alloc(4096);
  REQUIRE(wide != nullptr);
  Api32::Id flong = e.by_type[FLD_LONG][0];
  Engine<Api32>::Model wm;
  for (long v : l_wide) {
    std::string b = bytes_of(&v, sizeof v);
    REQUIRE(Api32::add(wide, flong, const_cast<char *>(b.data()),
                       (Api32::Len)b.size()) == 1);
    wm[flong].push_back(b);
  }
  e.verify(wide, wm);
  Api32::freeb(wide);
}
