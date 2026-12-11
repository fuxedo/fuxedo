// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// 16-bit FML ("FML16"), the classic fielded-buffer flavor used by
// long-lived applications (bankapp among them). Same programming
// model as FML32 with 16-bit field identifiers and no nested FML32.
// Only what real applications use is implemented; the layout is
// fuxedo-internal (both ends of a call are fuxedo-built), the API
// and semantics follow the platform. Like the platform, the calls
// answer 1 on success and -1 on error with Ferror set; write new
// code as != -1, never as a boolean test.

#ifndef FUXEDO_FML_H
#define FUXEDO_FML_H

#include <stddef.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FLD_SHORT 0
#define FLD_LONG 1
#define FLD_CHAR 2
#define FLD_FLOAT 3
#define FLD_DOUBLE 4
#define FLD_STRING 5
#define FLD_CARRAY 6

#define FLD_MAX 14

#ifndef BADFLDID
#define FMLTYPE "FML"
#define VIEWTYPE "VIEW"

#define BADFLDID (FLDID)0
#endif
#ifndef FIRSTFLDID
#define FIRSTFLDID (FLDID)0
#endif
#ifndef FIRSTFLD
#define FIRSTFLD FIRSTFLDID
#endif

/* field id: value type in the top 3 bits, number in the low 13 */
typedef unsigned short FLDID;
typedef unsigned short FLDLEN;
typedef int FLDOCC;

FLDID Fmkfldid(int type, FLDID num);
int Fldtype(FLDID id);
FLDOCC Fldno(FLDID id);

struct fbfr;
typedef struct fbfr FBFR;
struct Fbfr32;
typedef struct Fbfr32 FBFR32;

extern int Ferror;

/* operations used by the classic applications (bankapp et al) */
extern int Fadd(FBFR *fb, FLDID fieldid, char *value, FLDLEN len);
extern int Fappend(FBFR *fb, FLDID fieldid, char *value, FLDLEN len);
extern int Fcmp(FBFR *fb1, FBFR *fb2);
extern long Fchksum(FBFR *fb);
extern int Fgetlast(FBFR *fb, FLDID fieldid, FLDOCC *occ, char *value,
                    FLDLEN *len);
extern char *Fgetalloc(FBFR *fb, FLDID fieldid, FLDOCC occ, FLDLEN *extralen);
extern FLDOCC Ffindocc(FBFR *fb, FLDID fieldid, char *value, FLDLEN len);
extern int Fchg(FBFR *fb, FLDID fieldid, FLDOCC occ, char *value,
                FLDLEN len);
extern int Fdel(FBFR *fb, FLDID fieldid, FLDOCC occ);
extern FLDOCC Fdelall(FBFR *fb, FLDID fieldid);
extern char *Ffind(FBFR *fb, FLDID fieldid, FLDOCC occ, FLDLEN *len);
extern int Fget(FBFR *fb, FLDID fieldid, FLDOCC occ, char *value,
                FLDLEN *len);
extern char *Fvals(FBFR *fb, FLDID fieldid, FLDOCC occ);
extern long Fvall(FBFR *fb, FLDID fieldid, FLDOCC occ);
extern long Fsizeof(FBFR *fb);
extern int Fielded(FBFR *fb);
extern long Fused(FBFR *fb);
extern FLDOCC Fcount(FBFR *fb, FLDID fieldid);
extern FLDOCC Foccur(FBFR *fb, FLDID fieldid);
extern int Finit(FBFR *fb, FLDLEN buflen);
extern int Findex(FBFR *fb, FLDOCC intvl);
extern FLDOCC Funindex(FBFR *fb);
extern FBFR *Falloc(FLDOCC flds, FLDLEN len);
extern void Ffree(FBFR *fb);
extern const char *Fstrerror(int err);
extern int Fprint(FBFR *fb);
extern int Ffprint(FBFR *fb, FILE *iop);
extern int Fwrite(FBFR *fb, FILE *iop);
extern int Fread(FBFR *fb, FILE *iop);
extern int Fextread(FBFR *fbfr, FILE *iop);
extern long Fneeded(FLDOCC fields, FLDLEN size);
extern long Funused(FBFR *fb);
extern long Fidxused(FBFR *fb);
extern int Frstrindex(FBFR *fb, FLDOCC numidx);
extern FLDOCC Fnum(FBFR *fb);
extern long Flen(FBFR *fb, FLDID fieldid, FLDOCC occ);
extern char *Fname(FLDID fieldid);
extern int Fnext(FBFR *fb, FLDID *fieldid, FLDOCC *occ, char *value,
                 FLDLEN *len);
extern int Fconcat(FBFR *dest, FBFR *src);
extern int Fcpy(FBFR *dest, FBFR *src);
extern int Fdelete(FBFR *fb, FLDID *fieldids);
extern char *Ffindlast(FBFR *fb, FLDID fieldid, FLDOCC *occ, FLDLEN *len);
extern int Fjoin(FBFR *dest, FBFR *src);
extern int Fojoin(FBFR *dest, FBFR *src);
extern int Fproj(FBFR *fb, FLDID *fieldids);
extern int Fprojcpy(FBFR *dest, FBFR *src, FLDID *fieldids);
extern int Fupdate(FBFR *dest, FBFR *src);
extern int Fpres(FBFR *fb, FLDID fieldid, FLDOCC occ);
extern FBFR *Frealloc(FBFR *fb, FLDOCC fields, FLDLEN size);
extern int Fmove(char *dest, FBFR *src);
extern char *Ftypcvt(FLDLEN *tolen, int totype, char *fromval, int fromtype,
                     FLDLEN fromlen);
extern int Fadds(FBFR *fb, FLDID fieldid, char *value);
extern int Fchgs(FBFR *fb, FLDID fieldid, FLDOCC occ, char *value);
extern char *Ffinds(FBFR *fb, FLDID fieldid, FLDOCC occ);
extern int Fgets(FBFR *fb, FLDID fieldid, FLDOCC occ, char *value);
extern char *Fgetsa(FBFR *fb, FLDID fieldid, FLDOCC occ, FLDLEN *extralen);
extern char *Fboolco(char *expression);
extern void Fboolpr(char *tree, FILE *iop);
extern int Fboolev(FBFR *fb, char *tree);
extern double Ffloatev(FBFR *fb, char *tree);
extern void F_error(char *msg);
extern void Fidnm_unload(void);
extern void Fnmid_unload(void);
#define FMLread Fread
#define FMLwrite Fwrite
extern long Fvneeded(char *viewname);
extern int Fvnull(char *cstruct, char *cname, FLDOCC occ, char *viewname);
extern int Fvsinit(char *cstruct, char *viewname);
extern int Fvselinit(char *cstruct, char *cname, char *viewname);
extern int Fvopt(char *cname, int option, char *viewname);
extern void Fvrefresh(void);
extern int Fvftos(FBFR *fb, char *cstruct, char *viewname);
extern int Fvstof(FBFR *fb, char *cstruct, int mode, char *viewname);
extern char *Fvboolco(char *expression, char *viewname);
extern int Fvboolev(char *cstruct, char *tree, char *viewname);
extern double Fvfloatev(char *cstruct, char *tree, char *viewname);
extern int Fvboolpr(char *tree, FILE *iop, char *viewname);

/* counted-length variants convert through the same engine as FML32 */
extern int CFadd(FBFR *fb, FLDID fieldid, char *value, FLDLEN len,
                 int usrdtyp);
extern int CFchg(FBFR *fb, FLDID fieldid, FLDOCC occ, char *value,
                 FLDLEN len, int usrdtyp);
extern char *CFfind(FBFR *fb, FLDID fieldid, FLDOCC occ, FLDLEN *len,
                    int usrdtyp);
extern int CFget(FBFR *fb, FLDID fieldid, FLDOCC occ, char *value,
                 FLDLEN *len, int usrdtyp);
extern char *CFgetalloc(FBFR *fb, FLDID fieldid, FLDOCC occ, int usrdtyp,
                        FLDLEN *extralen);
extern FLDOCC CFfindocc(FBFR *fb, FLDID fieldid, char *value, FLDLEN len,
                        int usrdtyp);

/* name-based lookup shares the FML32 field tables */
extern FLDID Fldid(char *name);

/* the type name behind a 16-bit field id; reserved type 7 and any
 * other unexpected type fail with FTYPERR */
extern char *Ftype(FLDID fieldid);

/* in-place converters between the 16-bit and 32-bit flavors, the
 * platform's (dest, src) shape */
extern int F16to32(FBFR32 *dest, FBFR *src);
extern int F32to16(FBFR *dest, FBFR32 *src);

/* error codes mirroring the platform numbers */
#define FMINERR -1
#ifndef FALIGNERR
#define FALIGNERR 1
#endif
#define FNOTFLD 2
#ifndef FNOSPACE
#define FNOSPACE 3
#endif
#ifndef FNOTPRES
#define FNOTPRES 4
#endif
#ifndef FBADFLD
#define FBADFLD 5
#endif
#ifndef FTYPERR
#define FTYPERR 6
#endif
#define FEUNIX 7
#define FBADNAME 8
#ifndef FMALLOC
#define FMALLOC 9
#endif
#define FALIGNMENT 10
#ifndef FSYNTAX
#define FSYNTAX 10
#endif
#ifndef FEINVAL
#define FEINVAL 13
#endif
#define FBADTBL 14
#define FBADVIEW 15
#define FVFSYNTAX 16
#define FVFOPEN 17
#define FBADACM 18
#define FNOCNAME 19
#define FEBADOP 20

#ifdef __cplusplus
}
#endif

#endif
