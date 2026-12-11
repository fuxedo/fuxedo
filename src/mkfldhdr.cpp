// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <clara.hpp>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <system_error>
#include <vector>

#include "fieldtbl32.h"
#include <fml.h>
#include "misc.h"

static std::string resolve_table(const std::string &file, bool flavor16) {
  if (!file.empty() && file[0] == '/') {
    return file;
  }
  auto dirs = fux::split(
      fux::util::getenv(flavor16 ? "FLDTBLDIR" : "FLDTBLDIR32", ""), ":");
  for (const auto &dir : dirs) {
    if (dir.empty()) {
      continue;
    }
    auto candidate = dir + "/" + file;
    std::ifstream in(candidate);
    if (in) {
      return candidate;
    }
  }
  return file;
}

static void process_file(const std::string &file,
                         const std::string &output_directory, bool flavor16) {
  std::ifstream fin;
  fin.exceptions(std::ifstream::failbit | std::ifstream::badbit);
  fin.open(resolve_table(file, flavor16));

  field_table_parser p(fin);
  p.parse();

  std::map<int, std::string> field_type_names;
  for (auto &f : field_types) {
    field_type_names.insert(std::make_pair(f.second, f.first));
  }

  std::ofstream fout;
  auto slash = file.find_last_of('/');
  std::string base = slash == std::string::npos ? file : file.substr(slash + 1);
  // the platform appends .h to the input name as given (t1.flds ->
  // t1.flds.h); stripping the extension breaks cross-tool builds
  fout.exceptions(std::ifstream::failbit | std::ifstream::badbit);
  fout.open(output_directory + "/" + base + ".h");
  for (auto &i : p.entries()) {
    if (i.c && !i.c->empty()) {
      fout << "// " << *(i.c) << std::endl;
    } else if (i.r) {
      fout << *(i.r) << std::endl;
    } else if (i.f) {
      if (flavor16) {
        auto id16 = Fmkfldid(Fldtype32(i.f->fieldid), Fldno32(i.f->fieldid));
        fout << "#define " << i.f->name << "\t((FLDID)" << id16 << ")";
      } else {
        fout << "#define " << i.f->name << "\t((FLDID32)" << i.f->fieldid << ")";
      }
      fout << "\t\t// " << i.f->name << "\t" << Fldno32(i.f->fieldid) << "\t"
           << field_type_names[Fldtype32(i.f->fieldid)] << "\t" << i.f->comment
           << std::endl;
    }
  }
}

static int mkfldhdr(int argc, char *argv[], bool flavor16) {
  bool show_help = false;

  std::string output_directory = ".";
  std::string noop_envlabel;
  std::vector<std::string> files;

  auto parser =
      clara::Help(show_help) |
      clara::Opt(output_directory,
                 "output_directory")["-d"]("output directory") |
      clara::Opt(noop_envlabel, "envlabel")["-E"](
          "environment label (accepted for compatibility; ignored)") |
      clara::Arg(files, "field_table")("field tables to process");

  auto result = parser.parse(clara::Args(argc, argv));
  if (show_help) {
    std::cout << parser;
    return 0;
  }
  if (!result || result.value().type() != clara::ParseResultType::Matched) {
    std::cerr << parser;
    return -1;
  }

  if (files.empty()) {
    auto tables = fux::util::getenv(flavor16 ? "FIELDTBLS" : "FIELDTBLS32", "");
    files = tables.empty() ? std::vector<std::string>{"fld.tbl"}
                           : fux::split(tables, ",");
  }

  try {
    for (auto &file : files) {
      process_file(file, output_directory, flavor16);
    }
  } catch (const std::system_error &e) {
    std::cerr << e.code().message() << std::endl;
    return -1;
  } catch (const std::exception &e) {
    std::cerr << e.what() << std::endl;
    return -1;
  }

  return 0;
}

extern "C" int _mkfldhdr_main(int argc, char *argv[]) {
  return mkfldhdr(argc, argv, true);
}

extern "C" int _mkfldhdr32_main(int argc, char *argv[]) {
  return mkfldhdr(argc, argv, false);
}
