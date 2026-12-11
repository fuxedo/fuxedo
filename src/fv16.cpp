// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <fml.h>

#include "fml16conv.h"
#include "view32.h"

long Fvneeded(char *viewname) {
  if (viewname == nullptr) {
    fux::fml16::error(FEINVAL);
    return -1;
  }
  auto view = fux::view::get16(viewname);
  return view == nullptr ? -1 : view->vsize;
}

int Fvnull(char *cstruct, char *cname, FLDOCC occ, char *viewname) {
  if (cstruct == nullptr || cname == nullptr || viewname == nullptr) {
    fux::fml16::error(FEINVAL);
    return -1;
  }
  auto view = fux::view::get16(viewname);
  if (view == nullptr) return -1;
  auto *member = fux::view::find_member(*view, cname);
  if (member == nullptr) {
    fux::fml16::error(FNOCNAME);
    return -1;
  }
  if (occ < 0 || occ >= member->count) {
    fux::fml16::error(FNOCNAME);
    return 1;
  }
  return fux::view::is_null(
             *member, cstruct + member->off + occ * member->elsize)
             ? 1
             : 0;
}

int Fvsinit(char *cstruct, char *viewname) {
  if (cstruct == nullptr || viewname == nullptr) {
    fux::fml16::error(FEINVAL);
    return -1;
  }
  auto view = fux::view::get16(viewname);
  if (view == nullptr) return -1;
  fux::view::sinit(cstruct, *view);
  return 1;
}

int Fvselinit(char *cstruct, char *cname, char *viewname) {
  if (cstruct == nullptr || cname == nullptr || viewname == nullptr) {
    fux::fml16::error(FEINVAL);
    return -1;
  }
  auto view = fux::view::get16(viewname);
  if (view == nullptr) return -1;
  auto *member = const_cast<fux::view::member *>(
      fux::view::find_member(*view, cname));
  if (member == nullptr) {
    fux::fml16::error(FNOCNAME);
    return -1;
  }
  fux::view::selinit(cstruct, *member);
  return 1;
}

int Fvopt(char *cname, int option, char *viewname) {
  if (cname == nullptr || viewname == nullptr) {
    fux::fml16::error(FEINVAL);
    return -1;
  }
  if (option != F_OFF && option != F_FTOS && option != F_STOF &&
      option != F_BOTH) {
    fux::fml16::error(FEINVAL);
    return -1;
  }
  auto view = fux::view::get16(viewname);
  if (view == nullptr) return -1;
  auto *member = const_cast<fux::view::member *>(
      fux::view::find_member(*view, cname));
  if (member == nullptr) {
    fux::fml16::error(FNOCNAME);
    return -1;
  }
  member->flags &= ~(F_STOF | F_FTOS);
  member->flags |= option;
  return 1;
}

void Fvrefresh() { fux::view::refresh(); }

int Fvftos(FBFR *fb, char *cstruct, char *viewname) {
  if (fb == nullptr || cstruct == nullptr || viewname == nullptr) {
    fux::fml16::error(FEINVAL);
    return -1;
  }
  auto view = fux::view::get16(viewname);
  if (view == nullptr) return -1;
  auto converted = fux::fml16::to_fml32(fb);
  if (converted == nullptr) return -1;
  auto rc = fux::view::to_struct(converted, cstruct, *view);
  Ffree32(converted);
  return rc == -1 ? fux::fml16::map_error() : 1;
}

int Fvstof(FBFR *fb, char *cstruct, int mode, char *viewname) {
  if (fb == nullptr || cstruct == nullptr || viewname == nullptr) {
    fux::fml16::error(FEINVAL);
    return -1;
  }
  if (mode != FUPDATE && mode != FJOIN && mode != FOJOIN && mode != FCONCAT) {
    fux::fml16::error(FEINVAL);
    return -1;
  }
  auto view = fux::view::get16(viewname);
  if (view == nullptr) return -1;
  auto converted = fux::fml16::to_fml32(fb);
  if (converted == nullptr) return -1;
  auto rc = fux::view::from_struct(converted, cstruct, mode, *view);
  if (rc == -1) {
    Ffree32(converted);
    return fux::fml16::map_error();
  }
  rc = fux::fml16::from_fml32(fb, converted);
  Ffree32(converted);
  return rc;
}
